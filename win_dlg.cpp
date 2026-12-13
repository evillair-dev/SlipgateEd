//==============================
//	win_dlg.c
//==============================

#include "pre.h"
#include "qe3.h"
#include "win_dlg.h"
#include "select.h"
#include "map.h"
#include "CameraView.h"
#include "GridView.h"
#include "ZView.h"
#include "CmdImportMap.h"
#include "WndEntity.h"
#include "modify.h"
#include "transform.h"
#include "strlib.h"
#include "Theme.h"
#include "Window.h"

#pragma warning(disable: 4800)	// 'LRESULT': forcing value to bool 'true' or 'false' (performance warning)

HWND g_hwndSetKeyvalsDlg;


std::string GetDialogText(HWND hDlg, int dlgItem)
{
	char buf[1024];
	GetDlgItemText(hDlg, dlgItem, buf, 1024);
	return std::string(buf);
}
int GetDialogInt(HWND hDlg, int dlgItem)
{
	char buf[64];
	GetDlgItemText(hDlg, dlgItem, buf, 64);
	return atoi(buf);
}
double GetDialogFloat(HWND hDlg, int dlgItem)
{
	char buf[128];
	GetDlgItemText(hDlg, dlgItem, buf, 128);
	return atof(buf);
}

BOOL SetDialogText(HWND hDlg, int dlgItem, const std::string& str)
{
	return SetDlgItemText(hDlg, dlgItem, str.data());
}
BOOL SetDialogInt(HWND hDlg, int dlgItem, int i)
{
	char buf[64];
	sprintf_s(buf, "%i", i);
	return SetDlgItemText(hDlg, dlgItem, buf);
}
BOOL SetDialogFloat(HWND hDlg, int dlgItem, double f)
{
	std::string buf = strlib::DoubleToStringNice(f);
	return SetDialogText(hDlg, dlgItem, buf);
}

/*
=====================================================================

	COLOR

	our own picker, themed like the rest of the app: a saturation /
	brightness square, a hue strip, old/new preview, R G B and hex fields,
	the color as Quake writes it (0-1), light presets and recent picks
=====================================================================
*/

vec3 g_lastColor;

#define CP_W		480
#define CP_H		400
#define CP_SQ		256		// saturation/brightness square
#define CP_PAD		16
#define CP_HUEX		(CP_PAD + CP_SQ + 12)
#define CP_HUEW		22
#define CP_COLX		(CP_HUEX + CP_HUEW + 18)	// right column
#define CP_SWATCH	20
#define CP_SWGAP	4
#define CP_SWX		(CP_PAD + 60)
#define CP_ROW1		(CP_PAD + CP_SQ + 16)
#define CP_ROW2		(CP_ROW1 + CP_SWATCH + 8)
#define CP_FOOTER	52
#define CP_COUNT	16

#define IDC_CP_R	5101
#define IDC_CP_G	5102
#define IDC_CP_B	5103
#define IDC_CP_HEX	5104

// colors that suit Quake lights
static const COLORREF cpPresets[CP_COUNT] = {
	RGB(255, 255, 255), RGB(255, 236, 200), RGB(255, 200, 140), RGB(255, 170, 90),
	RGB(255, 120, 40),  RGB(255, 80, 20),   RGB(255, 60, 40),   RGB(255, 220, 90),
	RGB(160, 255, 60),  RGB(120, 255, 120), RGB(90, 220, 220),  RGB(200, 220, 255),
	RGB(110, 150, 255), RGB(190, 110, 255), RGB(255, 130, 200), RGB(160, 160, 160)
};

struct colorPick_t
{
	float h, s, v;		// the master value: keeps the hue while grey
	COLORREF old;
	int drag;			// 0 none, 1 square, 2 hue strip
	bool updating;		// setting the fields ourselves
	HBITMAP square;		// for the current hue
	float squareHue;
	HBITMAP hue;
	bool forMap;		// show the value as the map writes it
};

static COLORREF cpRecent[CP_COUNT];
static int cpRecentCount = -1;	// -1: not loaded from the registry yet

static void CP_LoadRecent()
{
	if (cpRecentCount >= 0)
		return;
	cpRecentCount = 0;
	COLORREF buf[CP_COUNT + 1] = {};
	long size = sizeof(buf);
	if (Sys_RegistryLoadInfo("ColorRecent", buf, &size) && size == sizeof(buf))
	{
		cpRecentCount = min(max(0, (int)buf[0]), CP_COUNT);
		memcpy(cpRecent, buf + 1, sizeof(cpRecent));
	}
}

static void CP_AddRecent(COLORREF c)
{
	int i = 0;
	for (; i < cpRecentCount && cpRecent[i] != c; i++);
	if (i == cpRecentCount && cpRecentCount < CP_COUNT)
		cpRecentCount++;
	if (i >= CP_COUNT)
		i = CP_COUNT - 1;
	memmove(cpRecent + 1, cpRecent, i * sizeof(COLORREF));	// newest first
	cpRecent[0] = c;
	COLORREF buf[CP_COUNT + 1];
	buf[0] = cpRecentCount;
	memcpy(buf + 1, cpRecent, sizeof(cpRecent));
	Sys_RegistrySaveInfo("ColorRecent", buf, sizeof(buf));
}

static COLORREF CP_HsvToRgb(float h, float s, float v)
{
	h = fmodf(h, 360.0f);
	if (h < 0) h += 360.0f;
	float c = v * s, x = c * (1 - fabsf(fmodf(h / 60.0f, 2.0f) - 1)), m = v - c;
	float r, g, b;
	if (h < 60)		  { r = c; g = x; b = 0; }
	else if (h < 120) { r = x; g = c; b = 0; }
	else if (h < 180) { r = 0; g = c; b = x; }
	else if (h < 240) { r = 0; g = x; b = c; }
	else if (h < 300) { r = x; g = 0; b = c; }
	else			  { r = c; g = 0; b = x; }
	return RGB(lroundf((r + m) * 255), lroundf((g + m) * 255), lroundf((b + m) * 255));
}

static void CP_RgbToHsv(COLORREF c, float &h, float &s, float &v)
{
	float r = GetRValue(c) / 255.0f, g = GetGValue(c) / 255.0f, b = GetBValue(c) / 255.0f;
	float mx = max(r, max(g, b)), mn = min(r, min(g, b)), d = mx - mn;
	v = mx;
	s = mx > 0 ? d / mx : 0;
	if (d <= 0)
		return;		// grey: keep the hue it had
	if (mx == r)		h = 60 * fmodf((g - b) / d, 6.0f);
	else if (mx == g)	h = 60 * ((b - r) / d + 2);
	else				h = 60 * ((r - g) / d + 4);
	if (h < 0) h += 360;
}

static COLORREF CP_Color(colorPick_t *cp) { return CP_HsvToRgb(cp->h, cp->s, cp->v); }

// a top-down 32-bit DIB filled by fn(x, y)
template <typename F>
static HBITMAP CP_MakeBitmap(int w, int h, F fn)
{
	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = w;
	bi.bmiHeader.biHeight = -h;
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	void *bits = NULL;
	HBITMAP bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
	if (!bmp || !bits)
		return bmp;
	DWORD *p = (DWORD*)bits;
	for (int y = 0; y < h; y++)
		for (int x = 0; x < w; x++)
		{
			COLORREF c = fn(x, y);
			*p++ = (GetRValue(c) << 16) | (GetGValue(c) << 8) | GetBValue(c);
		}
	return bmp;
}

static void CP_Blit(HDC dc, HBITMAP bmp, int x, int y, int w, int h)
{
	HDC mem = CreateCompatibleDC(dc);
	HGDIOBJ old = SelectObject(mem, bmp);
	BitBlt(dc, x, y, w, h, mem, 0, 0, SRCCOPY);
	SelectObject(mem, old);
	DeleteDC(mem);
}

static RECT CP_SwatchRect(int row, int i)
{
	int x = CP_SWX + i * (CP_SWATCH + CP_SWGAP), y = row ? CP_ROW2 : CP_ROW1;
	RECT r = { x, y, x + CP_SWATCH, y + CP_SWATCH };
	return r;
}

static RECT CP_PreviewRect() { RECT r = { CP_COLX, CP_PAD, CP_W - CP_PAD, CP_PAD + 64 }; return r; }

// fields follow the color
static void CP_UpdateFields(HWND dlg, colorPick_t *cp, int skip = 0)
{
	COLORREF c = CP_Color(cp);
	char sz[16];
	cp->updating = true;
	const int vals[3] = { GetRValue(c), GetGValue(c), GetBValue(c) };
	for (int i = 0; i < 3; i++)
	{
		if (IDC_CP_R + i == skip) continue;
		sprintf(sz, "%d", vals[i]);
		SetDlgItemTextA(dlg, IDC_CP_R + i, sz);
	}
	if (skip != IDC_CP_HEX)
	{
		sprintf(sz, "%02X%02X%02X", vals[0], vals[1], vals[2]);
		SetDlgItemTextA(dlg, IDC_CP_HEX, sz);
	}
	cp->updating = false;
	InvalidateRect(dlg, NULL, FALSE);
}

static void CP_SetColor(HWND dlg, colorPick_t *cp, COLORREF c, int skip = 0)
{
	CP_RgbToHsv(c, cp->h, cp->s, cp->v);
	CP_UpdateFields(dlg, cp, skip);
}

static void CP_Drag(HWND dlg, colorPick_t *cp, int x, int y)
{
	auto clamp01 = [](float f) { return f < 0 ? 0 : f > 1 ? 1 : f; };
	if (cp->drag == 1)
	{
		cp->s = clamp01((x - CP_PAD) / (float)(CP_SQ - 1));
		cp->v = 1 - clamp01((y - CP_PAD) / (float)(CP_SQ - 1));
	}
	else if (cp->drag == 2)
		cp->h = 360.0f * (1 - clamp01((y - CP_PAD) / (float)(CP_SQ - 1)));
	if (cp->h >= 360) cp->h = 359.99f;
	CP_UpdateFields(dlg, cp);
}

static void CP_Paint(HWND dlg, colorPick_t *cp, HDC dc)
{
	RECT r;
	GetClientRect(dlg, &r);
	Theme::Fill(dc, r, Theme::Panel);
	RECT footer = r;
	footer.top = r.bottom - CP_FOOTER;
	Theme::Fill(dc, footer, Theme::Panel);	// no darker band under the buttons: like the ImGui panels
	SetBkMode(dc, TRANSPARENT);
	HGDIOBJ oldFont = SelectObject(dc, Theme::UIFont());

	// square for the current hue, made again only when the hue changes
	if (!cp->square || cp->squareHue != cp->h)
	{
		if (cp->square) DeleteObject(cp->square);
		float hue = cp->h;
		cp->square = CP_MakeBitmap(CP_SQ, CP_SQ, [hue](int x, int y) {
			return CP_HsvToRgb(hue, x / (float)(CP_SQ - 1), 1 - y / (float)(CP_SQ - 1)); });
		cp->squareHue = cp->h;
	}
	CP_Blit(dc, cp->square, CP_PAD, CP_PAD, CP_SQ, CP_SQ);
	CP_Blit(dc, cp->hue, CP_HUEX, CP_PAD, CP_HUEW, CP_SQ);
	RECT fr = { CP_PAD - 1, CP_PAD - 1, CP_PAD + CP_SQ + 1, CP_PAD + CP_SQ + 1 };
	Theme::Frame(dc, fr, Theme::Edge);
	RECT hr = { CP_HUEX - 1, CP_PAD - 1, CP_HUEX + CP_HUEW + 1, CP_PAD + CP_SQ + 1 };
	Theme::Frame(dc, hr, Theme::Edge);

	// square marker: a ring, dark on light colors and light on dark ones
	int mx = CP_PAD + lroundf(cp->s * (CP_SQ - 1)), my = CP_PAD + lroundf((1 - cp->v) * (CP_SQ - 1));
	HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
	HPEN ring = CreatePen(PS_SOLID, 2, cp->v > 0.6f && cp->s < 0.5f ? RGB(20, 20, 20) : RGB(245, 245, 245));
	HGDIOBJ oldPen = SelectObject(dc, ring);
	Ellipse(dc, mx - 6, my - 6, mx + 7, my + 7);
	SelectObject(dc, oldPen);
	DeleteObject(ring);
	SelectObject(dc, oldBrush);

	// hue marker: accent arrows on both sides
	int hy = CP_PAD + lroundf((1 - cp->h / 360.0f) * (CP_SQ - 1));
	HBRUSH accent = Theme::Brush(Theme::Accent);
	HGDIOBJ oldB2 = SelectObject(dc, accent);
	HGDIOBJ oldP2 = SelectObject(dc, GetStockObject(NULL_PEN));
	POINT left[3] = { { CP_HUEX - 7, hy - 5 }, { CP_HUEX - 1, hy }, { CP_HUEX - 7, hy + 5 } };
	POINT right[3] = { { CP_HUEX + CP_HUEW + 7, hy - 5 }, { CP_HUEX + CP_HUEW + 1, hy }, { CP_HUEX + CP_HUEW + 7, hy + 5 } };
	Polygon(dc, left, 3);
	Polygon(dc, right, 3);
	SelectObject(dc, oldP2);
	SelectObject(dc, oldB2);
	RECT hl = { CP_HUEX, hy, CP_HUEX + CP_HUEW, hy + 1 };
	Theme::Fill(dc, hl, RGB(245, 245, 245));

	// preview: new on top, old below (click it to go back)
	COLORREF c = CP_Color(cp);
	RECT pv = CP_PreviewRect();
	RECT top = pv, bot = pv;
	top.bottom = bot.top = (pv.top + pv.bottom) / 2;
	Theme::Fill(dc, top, c);
	Theme::Fill(dc, bot, cp->old);
	Theme::Frame(dc, pv, Theme::Edge);
	SetTextColor(dc, RGB(150, 150, 150));
	RECT lab = { pv.left, pv.bottom + 2, pv.right, pv.bottom + 20 };
	DrawTextA(dc, "new / old", -1, &lab, DT_CENTER | DT_SINGLELINE);

	// field labels
	SetTextColor(dc, Theme::Text);
	static const char *names[4] = { "Red", "Green", "Blue", "Hex  #" };
	for (int i = 0; i < 4; i++)
	{
		RECT l = { CP_COLX, 110 + i * 32, CP_COLX + 64, 110 + i * 32 + 24 };
		DrawTextA(dc, names[i], -1, &l, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	}

	// the value as it goes in the entity
	if (cp->forMap)
	{
	char q[64];
	vec3 f(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f);
	VecToString(f, q);
	RECT ql = { CP_COLX, 244, CP_W - CP_PAD, 262 };
	SetTextColor(dc, RGB(150, 150, 150));
	DrawTextA(dc, "In the map", -1, &ql, DT_LEFT | DT_SINGLELINE);
	OffsetRect(&ql, 0, 18);
	SetTextColor(dc, Theme::Accent);
	DrawTextA(dc, q, -1, &ql, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);
	}

	// swatch rows
	SetTextColor(dc, Theme::Text);
	for (int row = 0; row < 2; row++)
	{
		RECT l = { CP_PAD, row ? CP_ROW2 : CP_ROW1, CP_SWX - 6, (row ? CP_ROW2 : CP_ROW1) + CP_SWATCH };
		DrawTextA(dc, row ? "Recent" : "Presets", -1, &l, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
		for (int i = 0; i < CP_COUNT; i++)
		{
			RECT s = CP_SwatchRect(row, i);
			bool has = !row || i < cpRecentCount;
			COLORREF sc = row ? cpRecent[i] : cpPresets[i];
			if (has)
			{
				Theme::Fill(dc, s, sc);
				Theme::Frame(dc, s, sc == c ? Theme::Accent : Theme::Edge);
			}
			else
			{
				Theme::Fill(dc, s, Theme::Field);
				Theme::Frame(dc, s, Theme::Edge);
			}
		}
	}
	SelectObject(dc, oldFont);
}

static INT_PTR CALLBACK CP_Proc(HWND dlg, UINT msg, WPARAM wParam, LPARAM lParam)
{
	colorPick_t *cp = (colorPick_t*)GetWindowLongPtr(dlg, DWLP_USER);
	switch (msg)
	{
	case WM_INITDIALOG:
	{
		cp = (colorPick_t*)lParam;
		SetWindowLongPtr(dlg, DWLP_USER, (LONG_PTR)cp);
		SetWindowTextA(dlg, "Color");
		cp->hue = CP_MakeBitmap(CP_HUEW, CP_SQ, [](int, int y) {
			return CP_HsvToRgb(360.0f * (1 - y / (float)(CP_SQ - 1)), 1, 1); });

		RECT wr = { 0, 0, CP_W, CP_H };
		AdjustWindowRectEx(&wr, GetWindowLong(dlg, GWL_STYLE), FALSE, GetWindowLong(dlg, GWL_EXSTYLE));
		int w = wr.right - wr.left, h = wr.bottom - wr.top;
		HWND owner = GetWindow(dlg, GW_OWNER);
		MONITORINFO mi = { sizeof(mi) };
		GetMonitorInfo(MonitorFromWindow(owner ? owner : dlg, MONITOR_DEFAULTTOPRIMARY), &mi);
		RECT around = mi.rcWork;
		if (owner && IsWindowVisible(owner) && !IsIconic(owner))
			GetWindowRect(owner, &around);
		int x = (around.left + around.right - w) / 2, y = (around.top + around.bottom - h) / 2;
		x = max((int)mi.rcWork.left, min(x, (int)mi.rcWork.right - w));
		y = max((int)mi.rcWork.top, min(y, (int)mi.rcWork.bottom - h));
		SetWindowPos(dlg, NULL, x, y, w, h, SWP_NOZORDER | SWP_NOACTIVATE);

		HINSTANCE inst = GetModuleHandle(NULL);
		for (int i = 0; i < 4; i++)
		{
			HWND e = CreateWindowExA(0, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL | (i < 3 ? ES_NUMBER : ES_UPPERCASE),
				CP_COLX + 56, 110 + i * 32, i < 3 ? 56 : 80, 24, dlg, (HMENU)(INT_PTR)(IDC_CP_R + i), inst, NULL);
			SendMessage(e, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
			SendMessage(e, EM_SETLIMITTEXT, i < 3 ? 3 : 6, 0);
		}
		const int bw = 88, bh = 28, by = CP_H - CP_FOOTER + (CP_FOOTER - bh) / 2;
		HWND ok = CreateWindowExA(0, "BUTTON", "OK", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
			CP_W - CP_PAD - 2 * bw - 8, by, bw, bh, dlg, (HMENU)IDOK, inst, NULL);
		HWND cancel = CreateWindowExA(0, "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
			CP_W - CP_PAD - bw, by, bw, bh, dlg, (HMENU)IDCANCEL, inst, NULL);
		SendMessage(ok, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
		SendMessage(cancel, WM_SETFONT, (WPARAM)Theme::UIFont(), FALSE);
		Theme::DarkDialog(dlg);
		Window::DarkTitleBar(dlg);
		CP_UpdateFields(dlg, cp);
		SetFocus(ok);
		return FALSE;
	}
	case WM_ERASEBKGND:
		SetWindowLongPtr(dlg, DWLP_MSGRESULT, 1);
		return TRUE;
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(dlg, &ps);
		RECT c;
		GetClientRect(dlg, &c);
		HDC mem = CreateCompatibleDC(dc);
		HBITMAP bmp = CreateCompatibleBitmap(dc, c.right, c.bottom);
		HGDIOBJ oldBmp = SelectObject(mem, bmp);
		CP_Paint(dlg, cp, mem);
		BitBlt(dc, 0, 0, c.right, c.bottom, mem, 0, 0, SRCCOPY);
		SelectObject(mem, oldBmp);
		DeleteObject(bmp);
		DeleteDC(mem);
		EndPaint(dlg, &ps);
		return TRUE;
	}
	case WM_LBUTTONDOWN:
	case WM_LBUTTONDBLCLK:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		RECT sq = { CP_PAD - 4, CP_PAD - 4, CP_PAD + CP_SQ + 4, CP_PAD + CP_SQ + 4 };
		RECT hs = { CP_HUEX - 8, CP_PAD - 4, CP_HUEX + CP_HUEW + 8, CP_PAD + CP_SQ + 4 };
		RECT pv = CP_PreviewRect();
		pv.top = (pv.top + pv.bottom) / 2;
		if (PtInRect(&sq, p))		cp->drag = 1;
		else if (PtInRect(&hs, p))	cp->drag = 2;
		else if (PtInRect(&pv, p))
		{
			CP_SetColor(dlg, cp, cp->old);
			return TRUE;
		}
		else
		{
			for (int row = 0; row < 2; row++)
				for (int i = 0; i < (row ? cpRecentCount : CP_COUNT); i++)
				{
					RECT s = CP_SwatchRect(row, i);
					if (!PtInRect(&s, p))
						continue;
					CP_SetColor(dlg, cp, row ? cpRecent[i] : cpPresets[i]);
					if (msg == WM_LBUTTONDBLCLK)	// double-click picks it and closes
						PostMessage(dlg, WM_COMMAND, IDOK, 0);
					return TRUE;
				}
			return TRUE;
		}
		SetCapture(dlg);
		CP_Drag(dlg, cp, p.x, p.y);
		return TRUE;
	}
	case WM_MOUSEMOVE:
		if (cp && cp->drag && GetCapture() == dlg)
			CP_Drag(dlg, cp, (short)LOWORD(lParam), (short)HIWORD(lParam));
		return TRUE;
	case WM_LBUTTONUP:
	case WM_CAPTURECHANGED:
		if (cp) cp->drag = 0;
		if (msg == WM_LBUTTONUP && GetCapture() == dlg)
			ReleaseCapture();
		return TRUE;
	case WM_COMMAND:
	{
		int id = LOWORD(wParam);
		if (HIWORD(wParam) == EN_CHANGE && !cp->updating)
		{
			char sz[16] = "";
			GetDlgItemTextA(dlg, id, sz, sizeof(sz));
			COLORREF c = CP_Color(cp);
			if (id == IDC_CP_HEX)
			{
				if (strlen(sz) != 6 || strspn(sz, "0123456789ABCDEFabcdef") != 6)
					return TRUE;	// wait until it's a whole color
				unsigned v = strtoul(sz, NULL, 16);
				c = RGB((v >> 16) & 255, (v >> 8) & 255, v & 255);
			}
			else if (id >= IDC_CP_R && id <= IDC_CP_B)
			{
				if (!sz[0])
					return TRUE;
				int v = min(atoi(sz), 255);
				int rgb[3] = { GetRValue(c), GetGValue(c), GetBValue(c) };
				rgb[id - IDC_CP_R] = v;
				c = RGB(rgb[0], rgb[1], rgb[2]);
			}
			else
				break;
			CP_SetColor(dlg, cp, c, id);
			return TRUE;
		}
		if (HIWORD(wParam) == BN_SETFOCUS)
			return TRUE;
		if (id == IDOK || id == IDCANCEL)
		{
			EndDialog(dlg, id);
			return TRUE;
		}
		break;
	}
	case WM_DESTROY:
		if (cp)
		{
			if (cp->square) DeleteObject(cp->square);
			if (cp->hue) DeleteObject(cp->hue);
			cp->square = cp->hue = NULL;
		}
		break;
	}
	INT_PTR result = 0;
	if (Theme::DialogMessage(dlg, msg, wParam, lParam, result))
	{
		if (msg == WM_ERASEBKGND)
			return TRUE;
		return result;
	}
	return FALSE;
}

/*
============
DoColorSelect
============
*/
bool DoColorSelect(vec3 &rgbOut, bool forMap)
{
	return DoColorSelect(g_lastColor, rgbOut, forMap);
}

bool DoColorSelect(const vec3 rgbIn, vec3 &rgbOut, bool forMap)
{
	CP_LoadRecent();
	auto to255 = [](float f) { return (int)lroundf(min(max(f, 0.0f), 1.0f) * 255); };
	colorPick_t cp = {};
	cp.forMap = forMap;
	cp.old = RGB(to255(rgbIn.r), to255(rgbIn.g), to255(rgbIn.b));
	cp.h = 0;
	CP_RgbToHsv(cp.old, cp.h, cp.s, cp.v);

	// an empty in-memory template: the proc builds everything
	struct alignas(4) { DLGTEMPLATE t; WORD menu, cls, title, pad; } tpl = {};
	tpl.t.style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN | DS_MODALFRAME | DS_SETFOREGROUND;
	tpl.t.dwExtendedStyle = WS_EX_DLGMODALFRAME;
	INT_PTR res = DialogBoxIndirectParamA(GetModuleHandle(NULL), &tpl.t, g_hwndMain, CP_Proc, (LPARAM)&cp);
	if (res != IDOK)
		return false;

	COLORREF c = CP_Color(&cp);
	CP_AddRecent(c);
	rgbOut.r = GetRValue(c);
	rgbOut.g = GetGValue(c);
	rgbOut.b = GetBValue(c);
	rgbOut /= 255.0f;
	g_lastColor = rgbOut;
	return true;
}


/*
=====================================================================

	ABOUT

=====================================================================
*/

/*
============
AboutDlgProc
============
*/
INT_PTR CALLBACK AboutDlgProc( 
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	static HFONT titleFont = NULL;
	static HBITMAP header = NULL;
	static int headerH = 0;	// pixels: the header spans the dialog's width at the image's aspect
	if (uMsg == WM_PAINT && header)
	{	// the header image across the top, scaled smoothly
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(hwndDlg, &ps);
		RECT rc;
		GetClientRect(hwndDlg, &rc);
		BITMAP bm;
		GetObject(header, sizeof(bm), &bm);
		HDC mem = CreateCompatibleDC(dc);
		HGDIOBJ old = SelectObject(mem, header);
		SetStretchBltMode(dc, HALFTONE);
		SetBrushOrgEx(dc, 0, 0, NULL);
		StretchBlt(dc, 0, 0, rc.right, headerH, mem, 0, 0, bm.bmWidth, bm.bmHeight, SRCCOPY);
		SelectObject(mem, old);
		DeleteDC(mem);
		EndPaint(hwndDlg, &ps);
		return TRUE;
	}
	if (uMsg == WM_CTLCOLORSTATIC)
	{	// the GPU and licence lines dimmed
		const int id = GetDlgCtrlID((HWND)lParam);
		if (id == IDC_ABOUT_GLRENDERER || id == IDC_ABOUT_GLVERSION || id == IDC_ABOUT_GLVENDOR || id == IDC_ABOUT_GLEXTENSIONS)
		{
			HDC dc = (HDC)wParam;
			SetTextColor(dc, RGB(150, 150, 150));
			SetBkColor(dc, Theme::Panel);
			return (INT_PTR)Theme::Brush(Theme::Panel);
		}
	}
	INT_PTR themed;
	if (Theme::DialogMessage(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;
	if (uMsg == WM_INITDIALOG)
	{
		Theme::DarkDialog(hwndDlg);
		Window::DarkTitleBar(hwndDlg);
	}

	switch (uMsg)
    {
	case WM_INITDIALOG:
	{
		// a slightly bigger, bold title (after DarkDialog, which gives every control the UI font)
		if (!titleFont)
		{
			LOGFONTA lf = {};
			GetObjectA(Theme::UIFont(), sizeof(lf), &lf);
			lf.lfHeight = lf.lfHeight * 5 / 4;
			lf.lfWeight = FW_BOLD;
			titleFont = CreateFontIndirectA(&lf);
		}

		// room for the header: every control moves down by its height, and the dialog grows by it
		if (!header)
			header = (HBITMAP)LoadImageA(g_qeglobals.d_hInstance, MAKEINTRESOURCEA(IDB_ABOUT), IMAGE_BITMAP, 0, 0, LR_CREATEDIBSECTION);
		headerH = 0;
		if (header)
		{
			BITMAP bm;
			GetObject(header, sizeof(bm), &bm);
			RECT rc;
			GetClientRect(hwndDlg, &rc);
			headerH = MulDiv(rc.right, bm.bmHeight, bm.bmWidth);
			for (HWND c = GetWindow(hwndDlg, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
			{
				RECT r;
				GetWindowRect(c, &r);
				MapWindowPoints(NULL, hwndDlg, (POINT*)&r, 2);
				SetWindowPos(c, NULL, r.left, r.top + headerH, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
			}
			RECT w, p;
			GetWindowRect(hwndDlg, &w);
			GetWindowRect(GetParent(hwndDlg) ? GetParent(hwndDlg) : GetDesktopWindow(), &p);
			const int ww = w.right - w.left, wh = w.bottom - w.top + headerH;
			SetWindowPos(hwndDlg, NULL, (p.left + p.right - ww) / 2, (p.top + p.bottom - wh) / 2, ww, wh, SWP_NOZORDER | SWP_NOACTIVATE);
		}
		SendDlgItemMessage(hwndDlg, IDC_ABOUT_APPNAME, WM_SETFONT, (WPARAM)titleFont, FALSE);
		SetDialogText(hwndDlg, IDC_ABOUT_APPNAME, g_qeAppName);

		char	szTemp[1024];
		snprintf(szTemp, sizeof(szTemp), "%s  (%s)", (const char*)glGetString(GL_RENDERER), (const char*)glGetString(GL_VENDOR));
		SetDlgItemTextA(hwndDlg, IDC_ABOUT_GLRENDERER, szTemp);
		snprintf(szTemp, sizeof(szTemp), "OpenGL %s", (const char*)glGetString(GL_VERSION));
		SetDlgItemTextA(hwndDlg, IDC_ABOUT_GLVERSION, szTemp);
		return TRUE;
	}
	case WM_CLOSE:
		EndDialog(hwndDlg, 0);
		return 0;

	case WM_COMMAND:
		switch (LOWORD(wParam))
		{
		case IDOK:
			EndDialog(hwndDlg, 1);
			break;
		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			break;
		}
		return 0;
	}
	return FALSE;
}

/*
============
DoAbout
============
*/
void DoAbout ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_ABOUT), g_hwndMain, AboutDlgProc);
}


/*
=====================================================================

	FIND BRUSH

=====================================================================
*/

/*
============
FindBrush
============
*/
void FindBrush (int entitynum, int brushnum)
{
	Brush	   *b;
	Entity   *e;

	if (entitynum == 0)
		e = g_map.world;
	else
	{
		e = g_map.entities.Next();
		while (--entitynum)
		{
			e = e->Next();
			if (e == &g_map.entities)
			{
				Log::Warning("No such entity.");
				return;
			}
		}
	}

	b = e->brushes.ENext();
	if (b == &e->brushes)
	{
		Log::Warning("No such brush.");
		return;
	}

	while (brushnum--)
	{
		b = b->ENext();
		if (b == &e->brushes)
		{
			Log::Warning("No such brush.");
			return;
		}
	}

	Selection::SelectBrush(b);

	g_vGrid[0].Center((b->mins + b->maxs) * 0.5f);

	Log::Print("Selected.\n");
}

/*
=================
GetSelectionIndex
=================
*/
void GetSelectionIndex (int *entity, int *brush)
{
	Brush		*b, *b2;
	Entity	*e;

	*entity = *brush = 0;

	b = g_brSelectedBrushes.Next();
	if (b == &g_brSelectedBrushes)
		return;

	// find entity
	if (!b->owner->IsWorld())
	{
		(*entity)++;
		for (e = g_map.entities.Next(); e != &g_map.entities; e = e->Next(), (*entity)++)
			;
	}

	// find brush
	for (b2 = b->owner->brushes.ENext(); (b2 != b) && (b2 != &b->owner->brushes); b2 = b2->ENext(), (*brush)++)
		;
}

/*
============
FindBrushDlgProc
============
*/
INT_PTR CALLBACK FindBrushDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	char	szEntity[256], szBrush[256];
	int		nEntity, nBrush;

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		// set entity and brush number
		GetSelectionIndex(&nEntity, &nBrush);
		sprintf(szEntity, "%d", nEntity);
		sprintf(szBrush, "%d", nBrush);
		SetDlgItemText(hwndDlg, IDC_EDIT_FINDENTITY, szEntity);
		SetDlgItemText(hwndDlg, IDC_EDIT_FINDBRUSH, szBrush);

		SetFocus(GetDlgItem(hwndDlg, IDC_EDIT_FINDBRUSH));
		return FALSE;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		case IDOK:
			GetDlgItemText(hwndDlg, IDC_EDIT_FINDENTITY, szEntity, 255);
			GetDlgItemText(hwndDlg, IDC_EDIT_FINDBRUSH, szBrush, 255);
			FindBrush(atoi(szEntity), atoi(szBrush));
			EndDialog(hwndDlg, 1);
			return TRUE;

		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			return TRUE;
		}
		return 0;
	}
	return FALSE;
}

/*
============
DoFindBrush
============
*/
void DoFindBrush ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_FINDBRUSH), g_hwndMain, FindBrushDlgProc);
}	


/*
=====================================================================

	ARBITRARY ROTATE

=====================================================================
*/


/*
============
RotateDlgProc
============
*/
INT_PTR CALLBACK RotateDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	int		nRotX, nRotY, nRotZ;	// sikk - Spinners
	float	f;
	char	sz[32], szCheck[8];

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		SetFocus(GetDlgItem(hwndDlg, IDC_EDIT_ROTX));
// sikk--->	For more precise rotation
		if (g_qeglobals.bGridSnap)
		{
			g_qeglobals.bGridSnap = false;
			g_bSnapCheck = true;
		}
// <---sikk
		return FALSE;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		case IDOK:
			GetDlgItemText(hwndDlg, IDCANCEL, szCheck, 8);
			if (strncmp(szCheck, "Close", 5))
			{
				// lunaran TODO: rotate once instead of issuing multiple commands for a rotate on more than one axis
				GetDlgItemText(hwndDlg, IDC_EDIT_ROTX, sz, sizeof(sz));
				f = atof(sz);
				if (f)
					Transform_RotateAxis(0, f, false);

				GetDlgItemText(hwndDlg, IDC_EDIT_ROTY, sz, sizeof(sz));
				f = atof(sz);
				if (f)
					Transform_RotateAxis(1, f, false);

				GetDlgItemText(hwndDlg, IDC_EDIT_ROTZ, sz, sizeof(sz));
				f = atof(sz);
				if (f)
					Transform_RotateAxis(2, f, false);
			}

// sikk--->	For more precise rotation
			if (g_bSnapCheck)
			{
				g_qeglobals.bGridSnap = true;
				g_bSnapCheck = false;
			}
// <---sikk
			EndDialog(hwndDlg, 1);
			return TRUE;

// sikk---> Added Apply Button
		case IDAPPLY:
			GetDlgItemText(hwndDlg, IDC_EDIT_ROTX, sz, sizeof(sz));
			f = atof(sz);
			if (f)
				Transform_RotateAxis(0, f, false);

			GetDlgItemText(hwndDlg, IDC_EDIT_ROTY, sz, sizeof(sz));
			f = atof(sz);
			if (f)
				Transform_RotateAxis(1, f, false);

			GetDlgItemText(hwndDlg, IDC_EDIT_ROTZ, sz, sizeof(sz));
			f = atof(sz);
			if (f)
				Transform_RotateAxis(2, f, false);

			SetDlgItemText(hwndDlg, IDCANCEL, "Close");
			
			WndMain_ForceUpdateWindows(W_SCENE);

			return TRUE;
// <---sikk

		case IDCANCEL:
// sikk--->	For more precise rotation
			if (g_bSnapCheck)
			{
				g_qeglobals.bGridSnap = true;
				g_bSnapCheck = false;
			}
// <---sikk
			EndDialog(hwndDlg, 0);
			return TRUE;
		}	
		return 0;

// sikk---> Spinners
	case WM_NOTIFY:
		switch (((LPNMHDR)lParam)->code) 
        {
		case UDN_DELTAPOS:
			switch ((int)wParam)
			{
			case IDC_SPIN_ROTX:
				if (((LPNMUPDOWN)lParam)->iDelta < 0) 
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_ROTX, sz, sizeof(sz));
					nRotX = atoi(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						nRotX += 90;
					else if (GetKeyState(VK_CONTROL) < 0)
						nRotX += 1;
					else
						nRotX += 15;
					if (nRotX >= 360)
						nRotX -= 360;
					sprintf(sz, "%d", nRotX);
					SetDlgItemText(hwndDlg, IDC_EDIT_ROTX, sz);
				}
				else
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_ROTX, sz, sizeof(sz));
					nRotX = atoi(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						nRotX -= 90;
					else if (GetKeyState(VK_CONTROL) < 0)
						nRotX -= 1;
					else
						nRotX -= 15;
					if (nRotX < 0)
						nRotX += 360;
					sprintf(sz, "%d", nRotX);
					SetDlgItemText(hwndDlg, IDC_EDIT_ROTX, sz);
				}
				break;

			case IDC_SPIN_ROTY:
				if (((LPNMUPDOWN)lParam)->iDelta < 0) 
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_ROTY, sz, sizeof(sz));
					nRotY = atoi(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						nRotY += 90;
					else if (GetKeyState(VK_CONTROL) < 0)
						nRotY += 1;
					else
						nRotY += 15;
					if (nRotY >= 360)
						nRotY -= 360;
					sprintf(sz, "%d", nRotY);
					SetDlgItemText(hwndDlg, IDC_EDIT_ROTY, sz);
				}
				else
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_ROTY, sz, sizeof(sz));
					nRotY = atoi(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						nRotY -= 90;
					else if (GetKeyState(VK_CONTROL) < 0)
						nRotY -= 1;
					else
						nRotY -= 15;
					if (nRotY < 0)
						nRotY += 360;
					sprintf(sz, "%d", nRotY);
					SetDlgItemText(hwndDlg, IDC_EDIT_ROTY, sz);
				}
				break;

			case IDC_SPIN_ROTZ:
				if (((LPNMUPDOWN)lParam)->iDelta < 0) 
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_ROTZ, sz, sizeof(sz));
					nRotZ = atoi(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						nRotZ += 90;
					else if (GetKeyState(VK_CONTROL) < 0)
						nRotZ += 1;
					else
						nRotZ += 15;
					if (nRotZ >= 360)
						nRotZ -= 360;
					sprintf(sz, "%d", nRotZ);
					SetDlgItemText(hwndDlg, IDC_EDIT_ROTZ, sz);
				}
				else
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_ROTZ, sz, sizeof(sz));
					nRotZ = atoi(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						nRotZ -= 90;
					else if (GetKeyState(VK_CONTROL) < 0)
						nRotZ -= 1;
					else
						nRotZ -= 15;
					if (nRotZ < 0)
						nRotZ += 360;
					sprintf(sz, "%d", nRotZ);
					SetDlgItemText(hwndDlg, IDC_EDIT_ROTZ, sz);
				}
				break;
			}
			return 0;
		}
		return 0;
// <---sikk 
	}

	return FALSE;
}

/*
============
DoRotate
============
*/
void DoRotate ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_ROTATE), g_hwndMain, RotateDlgProc);
}

		
/*
=====================================================================

	ARBITRARY SIDES

=====================================================================
*/

int	g_nType = 0;	// sikk - Brush Primitives

/*
============
SidesDlgProc
============
*/
INT_PTR CALLBACK SidesDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	HWND	h;
	char	sz[32];
	int		nSides;	// sikk - Spinner

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		if (g_nType == 1)
			SetWindowText(hwndDlg, "Arbitrary Sided Cone");
		if (g_nType == 2)
			SetWindowText(hwndDlg, "Arbitrary Sided Sphere");
		if (g_nType == 3)
			SetWindowText(hwndDlg, "Rock");
		if (g_nType == 4)
		{
			SetWindowText(hwndDlg, "Icosahedron");
			for (HWND c = GetWindow(hwndDlg, GW_CHILD); c; c = GetWindow(c, GW_HWNDNEXT))
			{	// subdivisions, not sides
				char t[16];
				GetWindowText(c, t, sizeof(t));
				if (!strcmp(t, "Sides:"))
					SetWindowText(c, "Detail:");
			}
		}
		h = GetDlgItem(hwndDlg, IDC_EDIT_SIDES);
		SetFocus (h);
// sikk--->	Spinners
		nSides = g_nType == 3 ? 20 : g_nType == 4 ? 1 : 3;	// Rock: faces, Icosahedron: subdivisions
		sprintf(sz, "%d", nSides);
		SetDlgItemText(hwndDlg, IDC_EDIT_SIDES, sz);
// <---sikk
// sikk--->	For more precision
		if (g_qeglobals.bGridSnap)
		{
			g_qeglobals.bGridSnap = false;
			g_bSnapCheck = true;
		}
// <---sikk
		return FALSE;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		
		case IDOK:
			GetDlgItemText(hwndDlg, IDC_EDIT_SIDES, sz, sizeof(sz));

// sikk---> Brush Primitives
			switch (g_nType)
			{
			case (1):
				Modify::MakeSidedCone(atoi(sz));
				break;
			case (2):
				Modify::MakeSidedSphere(atoi(sz));
				break;
			case (3):
				Modify::MakeRock(atoi(sz));
				break;
			case (4):
				Modify::MakeIcosahedron(atoi(sz));
				break;
//			case (3):
//				Brush_MakeSidedTorus(atoi(sz));
//				break;
			default:
				Modify::MakeSided(atoi(sz));
			}
// <---sikk
// sikk--->	For more precision
			if (g_bSnapCheck)
			{
				g_qeglobals.bGridSnap = true;
				g_bSnapCheck = false;
			}
// <---sikk

			EndDialog(hwndDlg, 1);
			break;

		case IDCANCEL:
// sikk--->	For more precision
			if (g_bSnapCheck)
			{
				g_qeglobals.bGridSnap = true;
				g_bSnapCheck = false;
			}
// <---sikk
			EndDialog(hwndDlg, 0);
			break;
		}
		return 0;

// sikk---> Spinners	
	case WM_NOTIFY:
		switch (((LPNMHDR)lParam)->code) 
        {
		case UDN_DELTAPOS:
			if (((LPNMUPDOWN)lParam)->iDelta < 0)
			{
				GetDlgItemText(hwndDlg, IDC_EDIT_SIDES, sz, sizeof(sz));
				nSides = atoi(sz);
				nSides += 1;
				if (g_nType == 4 && nSides > 3)
					nSides = 3;
				sprintf(sz, "%d", nSides);
				SetDlgItemText(hwndDlg, IDC_EDIT_SIDES, sz);
			}
			else
			{
				GetDlgItemText(hwndDlg, IDC_EDIT_SIDES, sz, sizeof(sz));
				nSides = atoi(sz);
				const int nMin = g_nType == 4 ? 0 : g_nType == 3 ? 8 : 3;
				if (nSides > nMin)
					nSides -= 1;
				else
					nSides = nMin;
				sprintf(sz, "%d", nSides);
				SetDlgItemText(hwndDlg, IDC_EDIT_SIDES, sz);
			}
			return 0;
		}
		return 0;
// <---sikk	

	default:
		return FALSE;
	}
}

/*
============
DoSides
============
*/
void DoSides (int nType)	// sikk - Brush Primitives (previously took no arguments)
{
	g_nType = nType;	// sikk - Brush Primitives
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_SIDES), g_hwndMain, SidesDlgProc);
}		



/*
=====================================================================

	KEYLIST/MOUSELIST

=====================================================================
*/

/*
============
KeylistDlgProc
============
*/
INT_PTR CALLBACK MouselistDlgProc(
	HWND	hwndDlg,// handle to dialog box
	UINT	uMsg,	// message
	WPARAM	wParam,	// first message parameter
	LPARAM	lParam 	// second message parameter
)
{
	INT_PTR themed;
	if (Theme::DialogMessage(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;
	if (uMsg == WM_INITDIALOG)
	{
		Theme::DarkDialog(hwndDlg);
		Window::DarkTitleBar(hwndDlg);
	}

	switch (uMsg)
	{
	case WM_INITDIALOG:
		{
		DWORD tab = 90;	// dialog units
		SendDlgItemMessage(hwndDlg, IDC_EDIT_MOUSELIST, EM_SETTABSTOPS, 1, (LPARAM)&tab);
		SetDlgItemText(hwndDlg, IDC_EDIT_MOUSELIST,
			"All Views\r\n"
			"============\r\n"
			"Drag divider\tResize panes\r\n"
			"\t(clip and brush tools, V/E modes\r\n"
			"\tchange what LMB does, see below)\r\n"
			"\r\n"
			"Grid Views\r\n"
			"============\r\n"
			"LMB\tSelect (replaces selection)\r\n"
			"LMB+Ctrl\tAdd / remove from selection\r\n"
			"LMB drag\tMove selection\r\n"
			"\tDrag outside it: move side\r\n"
			"\tNothing selected: create brush\r\n"
			"LMB+Ctrl drag\tShear\r\n"
			"LMB+Ctrl+Alt\tJump selection to cursor\r\n"
			"LMB+Shift\tToggle select, drag to paint\r\n"
			"LMB+Shift+Alt\tCycle through brushes\r\n"
			"Shift+DblClick\tSelect whole entity\r\n"
			"RMB drag\tPan\r\n"
			"RMB click\tContext menu\r\n"
			"RMB+Ctrl\tZoom\r\n"
			"MMB\tAim camera\r\n"
			"MMB+Ctrl / Alt\tPlace camera\r\n"
			"MMB+Shift\tMove Z checker\r\n"
			"Wheel\tZoom\r\n"
			"Wheel+Ctrl\tCycle selection under mouse\r\n"
			"\r\n"
			"Camera View\r\n"
			"============\r\n"
			"LMB\tSelect (replaces selection)\r\n"
			"LMB+Ctrl\tAdd / remove from selection\r\n"
			"LMB drag\tMove selection\r\n"
			"LMB+Alt drag\tMove selection vertically\r\n"
			"LMB+Ctrl drag\tShear\r\n"
			"LMB+Shift\tToggle select, drag to paint\r\n"
			"Shift+drag face\tMove that face (selected brush)\r\n"
			"Ctrl+Shift+drag\tPull new brush from face\r\n"
			"LMB+Shift+Alt\tCycle through brushes\r\n"
			"LMB+Ctrl+Shift\tSelect faces\r\n"
			"Ctrl+Shift+Alt\tSelect a single face\r\n"
			"Shift+DblClick\tSelect whole entity / all faces\r\n"
			"RMB drag\tLook around\r\n"
			"RMB + W A S D\tFly\r\n"
			"RMB+Shift\tOrbit\r\n"
			"RMB+Ctrl\tStrafe\r\n"
			"\t(classic camera style: RMB drives)\r\n"
			"MMB\tPick texture, apply to selection\r\n"
			"MMB+Shift\tApply texture to face\r\n"
			"MMB+Ctrl\tApply texture + alignment to brush\r\n"
			"MMB+Ctrl+Shift\tApply texture + alignment to face\r\n"
			"MMB+Alt drag\tWrap texture across faces\r\n"
			"Wheel\tMove forward / back\r\n"
			"Wheel+Ctrl\tCycle selection under mouse\r\n"
			"Wheel+Alt\tUp / down a floor\r\n"
			"\r\n"
			"Z View\r\n"
			"============\r\n"
			"LMB drag\tMove selection or its sides\r\n"
			"LMB+Shift\tSelect\r\n"
			"RMB drag\tScroll\r\n"
			"RMB+Ctrl\tZoom\r\n"
			"MMB+Ctrl\tMove camera\r\n"
			"Wheel\tScroll\r\n"
			"Wheel+Shift\tScroll faster\r\n"
			"Wheel+Ctrl\tZoom\r\n"
			"\r\n"
			"Clip Tool (X)\r\n"
			"============\r\n"
			"LMB\tPlace / drag clip point\r\n"
			"LMB+Alt drag\tQuick clip (or hold X)\r\n"
			"+Shift on release\tSplit instead\r\n"
			"Wheel over brush\tRound the cut (down = more)\r\n"
			"\r\n"
			"Draw Brushes Tool (B)\r\n"
			"============\r\n"
			"LMB\tPlace / drag point (grid views)\r\n"
			"LMB+Shift\tAdd at other end\r\n"
			"DblClick\tCreate brush\r\n"
			"\r\n"
			"Vertex / Edge Mode (V / E)\r\n"
			"============\r\n"
			"LMB\tSelect handle\r\n"
			"LMB+Ctrl\tAdd / remove handle\r\n"
			"LMB drag\tMove handles\r\n"
			"+Alt\tChange drag axis\r\n"
			"Drag empty space\tBox select (Ctrl adds)\r\n"
			"\r\n"
			"Textures\r\n"
			"============\r\n"
			"LMB\tApply, reset alignment\r\n"
			"MMB\tApply, keep alignment\r\n"
			"RMB drag\tScroll\r\n"
			"RMB+Ctrl drag\tScale thumbnails\r\n"
			"RMB click\tContext menu\r\n"
			"Wheel\tScroll\r\n"
			"Wheel+Shift\tScroll faster\r\n"
			"Wheel+Ctrl\tScale thumbnails\r\n"
			"\r\n"
			"Entities\r\n"
			"============\r\n"
			"DblClick class\tCreate entity / change class\r\n"
			"\r\n"
		);
		}
		return TRUE;

	case WM_CLOSE:
		EndDialog(hwndDlg, 0);
		return 0;

	case WM_COMMAND:
		switch (LOWORD(wParam))
		{
		case IDCLOSE:
			EndDialog(hwndDlg, 1);
			break;
		}
		return 0;
	}
	return FALSE;
}

void DoMouselist()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_MOUSELIST), g_hwndMain, MouselistDlgProc);
}

/*
============
KeylistDlgProc
============
*/
INT_PTR CALLBACK KeylistDlgProc ( 
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	INT_PTR themed;
	if (Theme::DialogMessage(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;
	if (uMsg == WM_INITDIALOG)
	{
		Theme::DarkDialog(hwndDlg);
		Window::DarkTitleBar(hwndDlg);
	}

	switch (uMsg)
    {
	case WM_INITDIALOG:
		{
		DWORD tab = 90;	// dialog units
		SendDlgItemMessage(hwndDlg, IDC_EDIT_KEYLIST, EM_SETTABSTOPS, 1, (LPARAM)&tab);
		SetDlgItemText(hwndDlg, IDC_EDIT_KEYLIST,
			"File\r\n"
			"============\r\n"
			"Ctrl+N\tNew map\r\n"
			"Ctrl+O\tOpen\r\n"
			"Ctrl+S\tSave\r\n"
			"Ctrl+Shift+S\tSave as\r\n"
			"Ctrl+Shift+M\tExport selection\r\n"
			"Ctrl+Shift+F\tFind brush or entity\r\n"
			"F9\tBuild and run\r\n"
			"Shift+F9\tBuild settings\r\n"
			"\r\n"
			"Panels and Info\r\n"
			"============\r\n"
			"N\tEntities\r\n"
			"T\tTextures\r\n"
			"S\tSurfaces\r\n"
			"O\tConsole\r\n"
			"Alt+1 / 2 / 3\tTop / Front / Side view\r\n"
			"Alt+4\tZ view\r\n"
			"F2\tMap info\r\n"
			"F3\tEntity info\r\n"
			"F4\tPreferences\r\n"
			"Q\tToggle size info\r\n"
			"\r\n"
			"Views\r\n"
			"============\r\n"
			"Tab\tCycle view under mouse\r\n"
			"Shift+Tab\tSwap grid and camera\r\n"
			"F\tDrag faces mode\r\n"
			"Ctrl+F\tFrame selection or map (2D, Z)\r\n"
			"\\\tCenter views on selection\r\n"
			"End\tLevel camera\r\n"
			"Home\tGrid zoom 100%\r\n"
			"Insert / Delete\tGrid zoom in / out\r\n"
			"Ctrl+Home\tZ zoom 100%\r\n"
			"Ctrl+Ins / Del\tZ zoom in / out\r\n"
			"Ctrl+\\\tCubic clipping\r\n"
			"Ctrl+[ / ]\tClip range nearer / farther\r\n"
			"\r\n"
			"Camera\r\n"
			"============\r\n"
			"Up / Down\tForward / back\r\n"
			"Left / Right\tTurn\r\n"
			"A / Z\tLook up / down\r\n"
			"D / C\tMove up / down\r\n"
			", / .\tStrafe left / right\r\n"
			"PgUp / PgDn\tFloor above / below\r\n"
			"\r\n"
			"Grid\r\n"
			"============\r\n"
			"1-9\tGrid size 1-256\r\n"
			"- / +\tGrid smaller / larger\r\n"
			"0\tShow grid\r\n"
			"\r\n"
			"Editing\r\n"
			"============\r\n"
			"Ctrl+Z / Ctrl+Y\tUndo / redo\r\n"
			"Ctrl+X / C / V\tCut / copy / paste\r\n"
			"Space + drag\tClone (see Preferences)\r\n"
			"Backspace\tDelete\r\n"
			"Alt+arrows\tNudge by grid\r\n"
			"Shift+D\tDrop to floor\r\n"
			"Ctrl+Shift+D\tDrop lift (func_plat) to floor\r\n"
			"Wheel on Value\tStep an entity number\r\n"
			"Shift+F\tFlip (view under mouse)\r\n"
			"R\tRotate (view under mouse)\r\n"
			"Ctrl+Shift+R\tArbitrary rotation\r\n"
			"\r\n"
			"Brushes and Entities\r\n"
			"============\r\n"
			"B\tDraw brushes tool\r\n"
			"X\tClip tool\r\n"
			"Enter\tClip / create drawn brush\r\n"
			"Shift+Enter\tSplit\r\n"
			"Ctrl+Enter\tFlip clip side\r\n"
			"V\tVertex mode\r\n"
			"E\tEdge mode\r\n"
			"Ctrl+B\tCone\r\n"
			"Ctrl+Shift+B\tSphere\r\n"
			"M  or  Alt+M\tCSG merge\r\n"
			"Alt+H\tCSG hollow\r\n"
			"Alt+S\tCSG subtract\r\n"
			"Ctrl+K\tConnect entities\r\n"
			"Ctrl+I\tMove brush into entity\r\n"
			"Ctrl+U\tMove brush to world\r\n"
			"K\tEntity color\r\n"
			"\r\n"
			"Selection and Visibility\r\n"
			"============\r\n"
			"Esc\tCancel / deselect\r\n"
			"I\tInvert\r\n"
			"Ctrl+A\tSelect all\r\n"
			"Ctrl+Shift+A\tSelect all of type\r\n"
			"Ctrl+G\tGroup selected objects\r\n"
			"Ctrl+Shift+G\tUngroup\r\n"
			"Ctrl+Alt+G\tRename groups\r\n"
			"Ctrl+T\tMatching texture\r\n"
			"Ctrl+E\tMatching key/value\r\n"
			"Alt+C\tComplete tall\r\n"
			"Alt+P\tPartial tall\r\n"
			"Alt+T\tTouching\r\n"
			"Alt+I\tInside\r\n"
			"H\tHide selected\r\n"
			"Shift+H\tHide unselected\r\n"
			"Ctrl+H\tShow hidden\r\n"
			"/\tIsolate selection\r\n"
			"\r\n"
			"Region\r\n"
			"============\r\n"
			"Alt+O\tRegion off\r\n"
			"Alt+B\tRegion from brush\r\n"
			"Alt+X / Y / Z\tRegion from XY / YZ / XZ\r\n"
			"\r\n"
			"Texturing\r\n"
			"============\r\n"
			"L\tTexture lock\r\n"
			"U\tHide unused textures\r\n"
			"Shift+arrows\tShift texture\r\n"
			"Ctrl+arrows\tScale texture\r\n"
			"Ctrl+Shift+Up/Dn\tRotate 1\r\n"
			"Ctrl+Shift+Lt/Rt\tRotate 15\r\n"
			"Ctrl+R\tFind / replace textures\r\n"
			"\r\n"
			"Leaks\r\n"
			"============\r\n"
			"Ctrl+. / Ctrl+,\tNext / previous leak point\r\n"
			"\r\n"
		);
		}
		return TRUE;

	case WM_CLOSE:
		EndDialog(hwndDlg, 0);
		return 0;

	case WM_COMMAND:
		switch (LOWORD(wParam))
		{
		case IDCLOSE:
			EndDialog(hwndDlg, 1);
			break;
		}
		return 0;
	}
	return FALSE;
}

/*
============
DoKeylist
============
*/
void DoKeylist ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_KEYLIST), g_hwndMain, KeylistDlgProc );
}
// <---sikk





// sikk---> Create Entity Dialog (*ripped from QE5)
/*
=====================================================================

	CREATE ENTITY

=====================================================================
*/

bool g_bPointBased, g_bBrushBased, g_bFromSelection;

/*
============
FillEntityListbox
============
*/
void FillEntityListbox (HWND hwnd, bool bPointbased, bool bBrushbased)
{
	EntClass   *pec;
	int			index;

	SendMessage(hwnd, LB_RESETCONTENT, 0, 0);

	for (auto ecIt = EntClass::cbegin(); ecIt != EntClass::cend(); ecIt++)
	{
		pec = *ecIt;
		if (pec->IsPointClass())
		{
			if (bPointbased)
			{
				index = SendMessage(hwnd, LB_ADDSTRING, 0, (LPARAM)pec->name.data());
				SendMessage(hwnd, LB_SETITEMDATA, index, (LPARAM)pec);
			}
		}
		else
		{
			if (bBrushbased)
			{
				index = SendMessage(hwnd, LB_ADDSTRING, 0, (LPARAM)pec->name.data());
				SendMessage(hwnd, LB_SETITEMDATA, index, (LPARAM)pec);
			}
		}
	}	
	SendMessage(hwnd, LB_SETCURSEL, (WPARAM)0, (LPARAM)0);
}

/*
============
ConfirmClassnameHack
============
*/
bool ConfirmClassnameHack(EntClass *desired)
{
	char	text[768];

	if (desired->IsPointClass())
		sprintf(text, "%s is a point entity. Are you sure you want to\ncreate one out of the selected brushes?", desired->name.c_str());
	else
		sprintf(text, "%s is a brush-based entity. Are you sure you want to create one with no brushes?", desired->name.c_str());

	return (Theme::Message(g_hwndMain, text, "SlipgateEd: Confirm Entity Creation", MB_OKCANCEL | MB_ICONQUESTION) == IDOK);
}

/*
============
CreateEntityDlg_Make
============
*/
bool CreateEntityDlg_Make (HWND h)
{
	int			index;
	EntClass	*pec;

	index = SendMessage(h, LB_GETCURSEL, 0, 0);
	pec = (EntClass *)SendMessage(h, LB_GETITEMDATA, index, 0);

	return Entity::Create(pec);
}

/*
============
CreateEntityDlgProc
============
*/
INT_PTR CALLBACK CreateEntityDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	static HWND	h;

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		h = GetDlgItem(hwndDlg, IDC_LIST_CREATEENTITY);
		FillEntityListbox(h, g_bPointBased, g_bBrushBased);
		SetFocus(h);
		return FALSE;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{
		case IDOK:
			if (CreateEntityDlg_Make(h))
				EndDialog(hwndDlg, 1);
			else
				SetFocus(hwndDlg);
			return TRUE;
			
		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			return TRUE;
			
		case IDC_LIST_CREATEENTITY:
			switch (HIWORD(wParam))
			{
			case LBN_DBLCLK:
				if (CreateEntityDlg_Make(h))
					EndDialog(hwndDlg, 1);
				else
					SetFocus(hwndDlg);
				break;
			}
			break;
		}
		return 0;
	}
	return FALSE;
}

/*
============
DoCreateEntity
============
*/
void DoCreateEntity (bool bPointbased, bool bBrushbased, bool bSel, const vec3 origin)
{
	g_bPointBased = bPointbased;
	g_bBrushBased = bBrushbased;
	g_bFromSelection = bSel;
	//if (!bSel)
		g_brSelectedBrushes.mins = origin;

	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_CREATEENTITY), g_hwndMain, CreateEntityDlgProc);
}
// <---sikk


// sikk---> Map Info Dialog
/*
=====================================================================

	MAP INFO

=====================================================================
*/

/*
============
MapInfoDlgProc
============
*/
INT_PTR CALLBACK MapInfoDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	static HWND	hList;
	int			nTotalBrushes = 0, 
				nTotalPointEnts = 0, 
				nTotalBrushEnts = 0, 
				nTotalFaces = 0,
				nCount = 0,
				nSkyBrushes = 0,
				nWaterBrushes = 0,
				nClipBrushes = 0;
	Brush    *pBrush;
	Face	   *pFace;
	Entity   *pEntity;
	EntClass   *pEClass;
	char		sz[256];
	int			nTabs[] = {128};

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
	{	// map format, under the Close button
		RECT lr = { 10, 166, 65, 178 }, cr = { 70, 165, 130, 177 };
		MapDialogRect(hwndDlg, &lr);
		MapDialogRect(hwndDlg, &cr);
		HFONT font = (HFONT)SendMessage(hwndDlg, WM_GETFONT, 0, 0);
		HWND lab = CreateWindowExA(0, "STATIC", "Map format:", WS_CHILD | WS_VISIBLE | SS_NOPREFIX | SS_RIGHT | SS_CENTERIMAGE,
			lr.left, lr.top, lr.right - lr.left, lr.bottom - lr.top, hwndDlg, (HMENU)(INT_PTR)4950, g_qeglobals.d_hInstance, NULL);
		HWND cb = CreateWindowExA(0, "COMBOBOX", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | CBS_DROPDOWNLIST,
			cr.left, cr.top, cr.right - cr.left, 120, hwndDlg, (HMENU)(INT_PTR)4951, g_qeglobals.d_hInstance, NULL);
		SendMessage(lab, WM_SETFONT, (WPARAM)font, FALSE);
		SendMessage(cb, WM_SETFONT, (WPARAM)font, FALSE);
		SendMessage(cb, CB_ADDSTRING, 0, (LPARAM)"Standard");
		SendMessage(cb, CB_ADDSTRING, 0, (LPARAM)"Valve220");
		SendMessage(cb, CB_SETCURSEL, g_map.valve220 ? 1 : 0, 0);
		Theme::DarkChild(cb, 0);
	}
		hList = GetDlgItem(hwndDlg, IDC_LIST_ENTITYBREAKDOWN);
		SendMessage(hList, LB_SETTABSTOPS, (WPARAM)1, (LPARAM)(LPINT)nTabs);

		for (pBrush = g_map.brActive.Next(); pBrush != &g_map.brActive; pBrush = pBrush->Next())
		{
			if (pBrush->owner->IsWorld())
			{
				// we don't want to count point entity faces 
				for (pFace = pBrush->faces; pFace; pFace = pFace->fnext)
					nTotalFaces++;
				nTotalBrushes++;
			}
			else if (pBrush->owner->IsPoint())
				nTotalPointEnts++;
			else
				nTotalBrushEnts++;

			std::string texname = pBrush->faces->texdef.Name();
			if (texname._Starts_with("sky"))
				nSkyBrushes++;
			if (texname._Starts_with("*"))
				nWaterBrushes++;
			if (texname._Starts_with("clip"))
				nClipBrushes++;
		}

		for (auto ecIt = EntClass::cbegin(); ecIt != EntClass::cend(); ecIt++) 
		{
			pEClass = *ecIt;
			for (pEntity = g_map.entities.Next(); pEntity != &g_map.entities; pEntity = pEntity->Next())
				if (pEntity->eclass->name == pEClass->name)
					nCount++;

			if (nCount)
			{
				sprintf(sz, "%s\t%d", pEClass->name.c_str(), nCount);
				SendMessage(hList, LB_ADDSTRING, 0, (LPARAM)(LPCTSTR)sz);
				nCount = 0;
			}
		}	
	
		SetDialogInt(hwndDlg, IDC_EDIT_TOTALBRUSHES, nTotalBrushes);
		SetDialogInt(hwndDlg, IDC_EDIT_TOTALBRUSHENTS, nTotalBrushEnts);
		SetDialogInt(hwndDlg, IDC_EDIT_TOTALPOINTENTS, nTotalPointEnts);
		SetDialogInt(hwndDlg, IDC_EDIT_TOTALFACES, nTotalFaces);
		SetDialogInt(hwndDlg, IDC_EDIT_TOTALTEXTURES, g_map.numTextures);
		SetDialogInt(hwndDlg, IDC_EDIT_SKYBRUSHES, nSkyBrushes);
		SetDialogInt(hwndDlg, IDC_EDIT_WATERBRUSHES, nWaterBrushes);
		SetDialogInt(hwndDlg, IDC_EDIT_CLIPBRUSHES, nClipBrushes);
		return TRUE;

	case WM_CLOSE:
		EndDialog(hwndDlg, 0);
		return 0;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		case IDOK:
			EndDialog(hwndDlg, 1);
			return TRUE;
		case 4951:
			if (HIWORD(wParam) == CBN_SELCHANGE)
			{
				if (!g_map.SetFormat(SendDlgItemMessage(hwndDlg, 4951, CB_GETCURSEL, 0, 0) == 1))
					SendDlgItemMessage(hwndDlg, 4951, CB_SETCURSEL, g_map.valve220 ? 1 : 0, 0);
			}
			return TRUE;
		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			break;
		}
		return 0;
	}
	return FALSE;
}

/*
============
DoMapInfo
============
*/
void DoMapInfo ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_MAPINFO), g_hwndMain, MapInfoDlgProc);
}
// <---sikk


// sikk---> Entity Info Dialog
/*
=====================================================================

	ENTITY INFO

FIXME: EntityInfo TreeView does not update  entities deleted from main
		app until map is saved/autosaved. Radiant's works the same way. 
=====================================================================
*/

/*
============
AddOneItem

This function fills in the TV_ITEM and TV_INSERTSTRUCT structures 
and adds the item to the tree view.
============
*/
HTREEITEM AddOneItem (HWND hWnd, HTREEITEM hParent, HTREEITEM hInsAfter,
					  LPSTR szText, Entity *pEntity)
{
	HTREEITEM		hItem;
	TVITEM			tvI;
	TVINSERTSTRUCT	tvIns;

	// The .pszText, .cchTextMax, and .lParam are filled in.
	tvI.mask = TVIF_TEXT | TVIF_PARAM;
	tvI.pszText = szText;
	tvI.cchTextMax = lstrlen(szText);
	tvI.lParam = (LPARAM)pEntity;

	tvIns.item = tvI;
	tvIns.hInsertAfter = hInsAfter;
	tvIns.hParent = hParent;
  
	// Insert the item into the tree.
	hItem = TreeView_InsertItem(hWnd, &tvIns);

	return (hItem);
}

/*
============
AddTreeViewItems
============
*/
void AddTreeViewItems (HWND hWnd, Entity *pEntArray[], int nCount)
{
	HTREEITEM hTRoot;
	int	i;


	// add root item
	hTRoot = AddOneItem(hWnd, TVI_ROOT, (HTREEITEM)TVI_ROOT, pEntArray[0]->eclass->name.data(), pEntArray[0]);
	
	// then add all valid array elements as subitems
	for (i = 0; i < nCount; i++)
		AddOneItem(hWnd, hTRoot, (HTREEITEM)TVI_LAST, pEntArray[i]->eclass->name.data(), pEntArray[i]);
}

/*
============
OnSelectionChange
============
*/
void OnSelectionChange (HWND hTree, HWND hList)
{
	HTREEITEM		hItem = TreeView_GetSelection(hTree);
	TVITEM			tvI;
	LVITEM			lvItem;
	Entity       *pEntity;
	EPair        *pEpair;
	std::string temp;

	// If root item is selected, clear List Control and return
	if (TreeView_GetChild(hTree, hItem))
	{
		ListView_DeleteAllItems(hList);
		return;
	}

	tvI.hItem = hItem;
	tvI.mask = TVIF_PARAM;

	ListView_DeleteAllItems(hList);
	lvItem.mask = LVIF_TEXT;

	if (hItem)
	{
		TreeView_GetItem(hTree, &tvI);
			
		pEntity = (Entity *)tvI.lParam;
					
		for (pEpair = pEntity->epairs; pEpair; pEpair = pEpair->next)
		{
			lvItem.iItem = 0;
			lvItem.iSubItem = 0;
			temp = pEpair->GetKey();
			lvItem.pszText = temp.data();
			ListView_InsertItem(hList, &lvItem);

			lvItem.iItem = 0;
			lvItem.iSubItem = 1;
			temp = pEpair->GetValue();
			lvItem.pszText = temp.data();
			ListView_SetItem(hList, &lvItem);
		}
	}
}

/*
============
OnSelect
============
*/
void OnSelect (HWND hTree)
{
	HTREEITEM hItem = TreeView_GetSelection(hTree);
	TVITEM tvI;

	// If root item is selected, do nothing and return
	if (TreeView_GetChild(hTree, hItem))
		return;

	tvI.hItem = hItem;
	tvI.mask = TVIF_PARAM;
	TreeView_GetItem(hTree, &tvI);

	if (hItem)
	{
		Entity *pEntity = (Entity *)tvI.lParam;
		if (pEntity)
		{
			Selection::DeselectAll();
			Selection::HandleBrush(pEntity->brushes.ENext(), true);
		}
	}

	// Center on selected entity and update the windows
	for (int i = 0; i < 4; i++)
		g_vGrid[i].PositionView();
	g_vCamera.PositionCenter();
	g_vZ.PositionCenter();
	WndMain_ForceUpdateWindows(W_SCENE);
}

/*
============
OnDelete
============
*/
void OnDelete (HWND hTree, HWND hList)
{
	HTREEITEM	hItem = TreeView_GetSelection(hTree);
	TVITEM		tvI;

	// If root item is selected, do nothing and return
	if (TreeView_GetChild(hTree, hItem))
		return;

	tvI.hItem = hItem;
	tvI.mask = 	TVIF_TEXT;
	TreeView_GetItem(hTree, &tvI);
	// If worldspawn is selected, do nothing and return
	// I guess is selects the last brush made but it is 
	// unnecessary to delete brushes this way
	if (!strcmp(tvI.pszText, "worldspawn"))
		return;

	if (hItem)
	{
		OnSelect(hTree);
		Modify::Delete();
		TreeView_DeleteItem(hTree, hItem);
		ListView_DeleteAllItems(hList);
	}

	WndMain_ForceUpdateWindows(W_SCENE); 
}

/*
============
EntityInfoDlgProc
============
*/
INT_PTR CALLBACK EntityInfoDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	static HWND	hTree, hList;
	Entity   *pEntity;
	Entity   *pEntArray[1024];
	EntClass   *pEClass;
	int			nCount = 0;
	HTREEITEM	hTRoot;


    LVCOLUMN	lvC;
	RECT rect;

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		hTree = GetDlgItem(hwndDlg, IDC_TREE_ENTITY);
		hList = GetDlgItem(hwndDlg, IDC_LIST_ENTITY);

		GetClientRect(hList, &rect);

		lvC.mask = LVCF_FMT | LVCF_WIDTH | LVCF_TEXT | LVCF_SUBITEM;
		lvC.fmt = LVCFMT_LEFT;		// left align the column
		lvC.cx = rect.right / 2;	// width of the column, in pixels

		lvC.pszText = "Key";
		lvC.iSubItem = 1;
		ListView_InsertColumn(hList, 0, &lvC);

		lvC.pszText = "Value";
		ListView_InsertColumn(hList, 1, &lvC);
		ListView_DeleteColumn(hList, 2);
		Theme::Paint(ListView_GetHeader(hList), Theme::PaintHeader);

		// add worldspawn entity first
		hTRoot = AddOneItem(hTree, TVI_ROOT, (HTREEITEM)TVI_ROOT, g_map.world->eclass->name.data(), g_map.world);
		AddOneItem(hTree, hTRoot, (HTREEITEM)TVI_LAST, g_map.world->eclass->name.data(), g_map.world);

		// Nested for loop to group entites. Take each avalible entity class
		// and check them with all active entites, pulling matches into an array.
		for (auto ecIt = EntClass::cbegin(); ecIt != EntClass::cend(); ecIt++)
		{
			pEClass = *ecIt;
			for (pEntity = g_map.entities.Next(); pEntity != &g_map.entities; pEntity = pEntity->Next())
			{
				if (pEntity->eclass->name == pEClass->name)
				{
					pEntArray[nCount] = pEntity;
					nCount++;
				}
			}

			if (nCount)
			{
				AddTreeViewItems(hTree, pEntArray, nCount);
				nCount = 0;
			}
		}
		return TRUE;

	case WM_CLOSE:
		EndDialog(hwndDlg, 0);
		return 0;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		case IDOK:
			EndDialog(hwndDlg, 1);
			return TRUE;
		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			break;
		case IDC_BUTTON_SELECT:
			OnSelect(hTree);
			return TRUE;
		case IDC_BUTTON_DELETE:
			OnDelete(hTree, hList);	// FIXME: crashes
			return TRUE;
		}
		return 0;

	case WM_NOTIFY:
		switch (((LPNMHDR)lParam)->code)
		{
		case TVN_SELCHANGED:
			OnSelectionChange(hTree, hList);
			break;

		case NM_DBLCLK:
			OnSelect(hTree);
			break;
		}
		return 0;
	}
	return FALSE;
}

/*
============
DoEntityInfo
============
*/
void DoEntityInfo ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_ENTITYINFO), g_hwndMain, EntityInfoDlgProc);
}
// <---sikk



// sikk---> Brush Scaling Dialog
/*
=====================================================================

	SCALE BRUSH

=====================================================================
*/

/*
============
ScaleDlgProc
============
*/
INT_PTR CALLBACK ScaleDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	float	fScaleX, fScaleY, fScaleZ;	// sikk - Spinners
	float	x, y, z;
	char	sz[32], szCheck[8];

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		SetFocus(GetDlgItem(hwndDlg, IDC_EDIT_SCALEX));
		// For more precise scaling
		if (g_qeglobals.bGridSnap)
		{
			g_qeglobals.bGridSnap = false;
			g_bSnapCheck = true;
		}

		SetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, "1.00");
		SetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, "1.00");
		SetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, "1.00");
		return FALSE;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		case IDOK:
			GetDlgItemText(hwndDlg, IDCANCEL, szCheck, 8);
			if (strncmp(szCheck, "Close", 5))
			{
				GetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, sz, sizeof(sz));
				x = atof(sz);
				GetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, sz, sizeof(sz));
				y = atof(sz);
				GetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, sz, sizeof(sz));
				z = atof(sz);

				Transform_Scale(x, y, z);
			}

			// For more precise scaling
			if (g_bSnapCheck)
			{
				g_qeglobals.bGridSnap = true;
				g_bSnapCheck = false;
			}
			EndDialog(hwndDlg, 1);
			WndMain_UpdateWindows(W_XY | W_Z | W_CAMERA);
			return TRUE;

		case IDAPPLY:
			GetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, sz, sizeof(sz));
			x = atof(sz);
			GetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, sz, sizeof(sz));
			y = atof(sz);
			GetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, sz, sizeof(sz));
			z = atof(sz);

			Transform_Scale(x, y, z);

			SetDlgItemText(hwndDlg, IDCANCEL, "Close");
			WndMain_ForceUpdateWindows(W_SCENE);			
			return TRUE;

		case IDCANCEL:
			// For more precise scaling
			if (g_bSnapCheck)
			{
				g_qeglobals.bGridSnap = true;
				g_bSnapCheck = false;
			}

			EndDialog(hwndDlg, 0);
			return TRUE;
		}	
		return 0;

	case WM_NOTIFY:
		switch (((LPNMHDR)lParam)->code) 
        {
		case UDN_DELTAPOS:
			switch ((int)wParam)
			{
			case IDC_SPIN_SCALEX:
				if (((LPNMUPDOWN)lParam)->iDelta < 0) 
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, sz, sizeof(sz));
					fScaleX = atof(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						fScaleX += 0.10f;
					else if (GetKeyState(VK_CONTROL) < 0)
						fScaleX += 0.01f;
					else
						fScaleX += 1.00f;
					sprintf(sz, "%1.2f", fScaleX);
					SetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, sz);
				}
				else
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, sz, sizeof(sz));
					fScaleX = atof(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						fScaleX -= 0.10f;
					else if (GetKeyState(VK_CONTROL) < 0)
						fScaleX -= 0.01f;
					else
						fScaleX -= 1.00f;
					if (fScaleX <= 0)
						fScaleX = 0.01f;
					sprintf(sz, "%1.2f", fScaleX);
					SetDlgItemText(hwndDlg, IDC_EDIT_SCALEX, sz);
				}
				break;

			case IDC_SPIN_SCALEY:
				if (((LPNMUPDOWN)lParam)->iDelta < 0) 
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, sz, sizeof(sz));
					fScaleY = atof(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						fScaleY += 0.10f;
					else if (GetKeyState(VK_CONTROL) < 0)
						fScaleY += 0.01f;
					else
						fScaleY += 1.00f;
					sprintf(sz, "%1.2f", fScaleY);
					SetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, sz);
				}
				else
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, sz, sizeof(sz));
					fScaleY = atof(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						fScaleY -= 0.10f;
					else if (GetKeyState(VK_CONTROL) < 0)
						fScaleY -= 0.01f;
					else
						fScaleY -= 1.00f;
					if (fScaleY <= 0)
						fScaleY = 0.01f;
					sprintf(sz, "%1.2f", fScaleY);
					SetDlgItemText(hwndDlg, IDC_EDIT_SCALEY, sz);
				}
				break;

			case IDC_SPIN_SCALEZ:
				if (((LPNMUPDOWN)lParam)->iDelta < 0) 
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, sz, sizeof(sz));
					fScaleZ = atof(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						fScaleZ += 0.10f;
					else if (GetKeyState(VK_CONTROL) < 0)
						fScaleZ += 0.01f;
					else
						fScaleZ += 1.00f;
					sprintf(sz, "%1.2f", fScaleZ);
					SetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, sz);
				}
				else
				{
					GetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, sz, sizeof(sz));
					fScaleZ = atof(sz);
					if (GetKeyState(VK_SHIFT) < 0)
						fScaleZ -= 0.10f;
					else if (GetKeyState(VK_CONTROL) < 0)
						fScaleZ -= 0.01f;
					else
						fScaleZ -= 1.00f;
					if (fScaleZ <= 0)
						fScaleZ = 0.01f;
					sprintf(sz, "%1.2f", fScaleZ);
					SetDlgItemText(hwndDlg, IDC_EDIT_SCALEZ, sz);
				}
				break;
			}
			return 0;
		}
		return 0;
	}

	return FALSE;
}

/*
============
DoScale
============
*/
void DoScale ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_SCALE), g_hwndMain, ScaleDlgProc);
}
// <---sikk 


// sikk---> Camera Speed Dialog
/*
=====================================================================

	CAMERA SPEED

=====================================================================
*/

/*
============
camera speed popup

a small flat slider under the toolbar button, the same steps as Camera Speed in
Preferences (10% to 400% of the old default) and the same setting, applied live.
closes with Esc, Enter, or a click anywhere else
============
*/
#define CAMSPD_W	260
#define CAMSPD_H	62
#define CAMSPD_100	1024	// CameraSpeed at 100%
#define CAMSPD_MAX	40		// steps of 10%

static DWORD g_camSpeedClosed;	// when the popup last closed

static int CamSpeed_Pos() { return min(max(1, (int)lroundf(g_cfgEditor.CameraSpeed * 10.0f / CAMSPD_100)), CAMSPD_MAX); }

static RECT CamSpeed_Track(HWND wnd)
{
	RECT c;
	GetClientRect(wnd, &c);
	RECT t = { c.left + 18, 38, c.right - 18, 42 };
	return t;
}

static int CamSpeed_X(HWND wnd, int pos)
{
	RECT t = CamSpeed_Track(wnd);
	return t.left + (t.right - t.left) * (pos - 1) / (CAMSPD_MAX - 1);
}

static void CamSpeed_Set(HWND wnd, int pos)
{
	pos = min(max(1, pos), CAMSPD_MAX);
	if (pos == CamSpeed_Pos())
		return;
	g_cfgEditor.CameraSpeed = pos * CAMSPD_100 / 10;
	InvalidateRect(wnd, NULL, FALSE);
}

static void CamSpeed_SetFromX(HWND wnd, int x)
{
	RECT t = CamSpeed_Track(wnd);
	CamSpeed_Set(wnd, 1 + (int)lroundf((x - t.left) * (CAMSPD_MAX - 1) / (float)max(1, (int)(t.right - t.left))));
}

static void CamSpeed_Paint(HWND wnd, HDC dc)
{
	RECT c;
	GetClientRect(wnd, &c);
	Theme::Fill(dc, c, Theme::Panel);
	Theme::Frame(dc, c, Theme::Edge);
	SetBkMode(dc, TRANSPARENT);
	HGDIOBJ oldFont = SelectObject(dc, Theme::UIFont());

	int pos = CamSpeed_Pos();
	char pct[16];
	sprintf(pct, "%d%%", pos * 10);
	RECT label = { c.left + 14, 6, c.right - 14, 28 };
	SetTextColor(dc, Theme::Text);
	DrawTextA(dc, "Camera Speed", -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	SetTextColor(dc, Theme::Accent);
	DrawTextA(dc, pct, -1, &label, DT_RIGHT | DT_VCENTER | DT_SINGLELINE);

	RECT t = CamSpeed_Track(wnd);
	int cy = (t.top + t.bottom) / 2;
	for (int v = 1; v <= CAMSPD_MAX; v++)
	{
		int x = CamSpeed_X(wnd, v);
		RECT tick = { x, cy + 8, x + 1, cy + (v % 5 ? 11 : 13) };
		Theme::Fill(dc, tick, Theme::Hot);
	}
	int tx = CamSpeed_X(wnd, pos);
	Theme::Fill(dc, t, Theme::Field);
	RECT fill = { t.left, t.top, tx, t.bottom };
	Theme::Fill(dc, fill, Theme::Accent);
	RECT knob = { tx - 6, cy - 9, tx + 6, cy + 9 };
	Theme::Fill(dc, knob, RGB(200, 202, 205));
	Theme::Frame(dc, knob, Theme::Accent);

	SelectObject(dc, oldFont);
}

static LRESULT CALLBACK CamSpeed_Proc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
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
		HDC mem = CreateCompatibleDC(dc);
		HBITMAP bmp = CreateCompatibleBitmap(dc, c.right, c.bottom);
		HGDIOBJ oldBmp = SelectObject(mem, bmp);
		CamSpeed_Paint(wnd, mem);
		BitBlt(dc, 0, 0, c.right, c.bottom, mem, 0, 0, SRCCOPY);
		SelectObject(mem, oldBmp);
		DeleteObject(bmp);
		DeleteDC(mem);
		EndPaint(wnd, &ps);
		return 0;
	}
	case WM_LBUTTONDOWN:
		SetCapture(wnd);
		CamSpeed_SetFromX(wnd, (short)LOWORD(lParam));
		return 0;
	case WM_MOUSEMOVE:
		if (GetCapture() == wnd)
			CamSpeed_SetFromX(wnd, (short)LOWORD(lParam));
		return 0;
	case WM_LBUTTONUP:
		if (GetCapture() == wnd)
			ReleaseCapture();
		return 0;
	case WM_MOUSEWHEEL:
		CamSpeed_Set(wnd, CamSpeed_Pos() + (GET_WHEEL_DELTA_WPARAM(wParam) > 0 ? 1 : -1));
		return 0;
	case WM_KEYDOWN:
		switch (wParam)
		{
		case VK_LEFT: case VK_DOWN:		CamSpeed_Set(wnd, CamSpeed_Pos() - 1); break;
		case VK_RIGHT: case VK_UP:		CamSpeed_Set(wnd, CamSpeed_Pos() + 1); break;
		case VK_PRIOR:					CamSpeed_Set(wnd, CamSpeed_Pos() + 5); break;
		case VK_NEXT:					CamSpeed_Set(wnd, CamSpeed_Pos() - 5); break;
		case VK_HOME:					CamSpeed_Set(wnd, 1); break;
		case VK_END:					CamSpeed_Set(wnd, CAMSPD_MAX); break;
		case VK_ESCAPE: case VK_RETURN:	DestroyWindow(wnd); break;
		}
		return 0;
	case WM_ACTIVATE:
		if (LOWORD(wParam) == WA_INACTIVE)
			PostMessage(wnd, WM_CLOSE, 0, 0);	// clicked somewhere else
		return 0;
	case WM_CLOSE:
		DestroyWindow(wnd);
		return 0;
	case WM_DESTROY:
		g_camSpeedClosed = GetTickCount();
		break;
	}
	return DefWindowProc(wnd, msg, wParam, lParam);
}

/*
============
DoCamSpeed
============
*/
void DoCamSpeed ()
{
	static HWND popup;
	if (popup && IsWindow(popup))
	{
		DestroyWindow(popup);	// the button again closes it
		popup = NULL;
		return;
	}
	// clicking the button while it's open already closed it on the way here
	if (GetTickCount() - g_camSpeedClosed < 300)
		return;

	static bool registered;
	if (!registered)
	{
		WNDCLASSA wc = {};
		wc.lpfnWndProc = CamSpeed_Proc;
		wc.hInstance = g_qeglobals.d_hInstance;
		wc.hCursor = LoadCursor(NULL, IDC_ARROW);
		wc.lpszClassName = "EqdCamSpeed";
		registered = RegisterClassA(&wc) != 0;
	}

	// open just below the cursor, kept on the monitor
	POINT p;
	GetCursorPos(&p);
	MONITORINFO mi = { sizeof(mi) };
	GetMonitorInfo(MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST), &mi);
	int x = min(max((int)mi.rcWork.left, (int)p.x - CAMSPD_W / 2), (int)mi.rcWork.right - CAMSPD_W);
	int y = min((int)p.y + 14, (int)mi.rcWork.bottom - CAMSPD_H);

	popup = CreateWindowExA(WS_EX_TOOLWINDOW, "EqdCamSpeed", "Camera Speed", WS_POPUP,
		x, y, CAMSPD_W, CAMSPD_H, g_hwndMain, NULL, g_qeglobals.d_hInstance, NULL);
	ShowWindow(popup, SW_SHOW);
	SetFocus(popup);
}
// <---sikk


// sikk---> Default Texture Scale Dialog
/*
=====================================================================

	DEFAULT TEXTURE SCALE

=====================================================================
*/

/*
============
DefaultTexScaleDlgProc
============
*/
INT_PTR CALLBACK DefaultTexScaleDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	HWND	h;
	char	sz[32];
	float	fScale;

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
		h = GetDlgItem(hwndDlg, IDC_EDIT_TEXSCALE);
		SetFocus (h);
		sprintf(sz, "%4.2f", g_qeglobals.d_fDefaultTexScale);
		SetDlgItemText(hwndDlg, IDC_EDIT_TEXSCALE, sz);
		return FALSE;

	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		case IDOK:
			GetDlgItemText(hwndDlg, IDC_EDIT_TEXSCALE, sz, sizeof(sz));
			g_qeglobals.d_fDefaultTexScale = atof(sz);
			EndDialog(hwndDlg, 1);
			break;

		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			break;
		}
		return 0;

// sikk---> Spinners	
	case WM_NOTIFY:
		switch (((LPNMHDR)lParam)->code) 
        {
		case UDN_DELTAPOS:
			if (((LPNMUPDOWN)lParam)->iDelta < 0)
			{
				GetDlgItemText(hwndDlg, IDC_EDIT_TEXSCALE, sz, sizeof(sz));
				fScale = atof(sz);
				fScale += 0.25f;
				sprintf(sz, "%4.2f", fScale);
				SetDlgItemText(hwndDlg, IDC_EDIT_TEXSCALE, sz);
			}
			else
			{
				GetDlgItemText(hwndDlg, IDC_EDIT_TEXSCALE, sz, sizeof(sz));
				fScale = atof(sz);
				if (fScale > 0.25f)
					fScale -= 0.25f;
				else
					fScale = 0.25f;
				sprintf(sz, "%4.2f", fScale);
				SetDlgItemText(hwndDlg, IDC_EDIT_TEXSCALE, sz);
			}
			return 0;
		}
		return 0;
// <---sikk	

	default:
		return FALSE;
	}
}

/*
============
DoDefaultTexScale
============
*/
void DoDefaultTexScale ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_TEXTURESCALE), g_hwndMain, DefaultTexScaleDlgProc);
}
// <---sikk


// sikk---> Find Key/Value Dialog
/*
=====================================================================

	FIND KEY/VALUE

=====================================================================
*/

/*
============
FindKeyValueDlgProc
============
*/
INT_PTR CALLBACK FindKeyValueDlgProc (
    HWND	hwndDlg,// handle to dialog box
    UINT	uMsg,	// message
    WPARAM	wParam,	// first message parameter
    LPARAM	lParam 	// second message parameter
   )
{
	char	szKey[256];
	char	szValue[256];

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
    {
	case WM_INITDIALOG:
	{
		HWND	h;
		h = GetDlgItem(hwndDlg, IDC_EDIT_FINDKEY);

		GetDlgItemText(g_wndEntity->w_hwndEntDialog, IDC_E_KEY_FIELD, szKey, 255);
		GetDlgItemText(g_wndEntity->w_hwndEntDialog, IDC_E_VALUE_FIELD, szValue, 255);
		SetDlgItemText(hwndDlg, IDC_EDIT_FINDKEY, szKey);
		SetDlgItemText(hwndDlg, IDC_EDIT_FINDVALUE, szValue);
		SetFocus(h);
		return FALSE;
	}
	case WM_COMMAND: 
		switch (LOWORD(wParam)) 
		{ 
		
		case IDOK:
			GetDlgItemText(hwndDlg, IDC_EDIT_FINDKEY, szKey, 255);
			GetDlgItemText(hwndDlg, IDC_EDIT_FINDVALUE, szValue, 255);
			Selection::MatchingKeyValue(szKey, szValue);

			EndDialog(hwndDlg, 1);
			return TRUE;

		case IDCANCEL:
			EndDialog(hwndDlg, 0);
			return TRUE;
		}	
	}
	return FALSE;
}

/*
============
DoFindKeyValue
============
*/
void DoFindKeyValue ()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_FINDKEYVALUE), g_hwndMain, FindKeyValueDlgProc);
}
// <---sikk







/*
=====================================================================

	SET KEY/VALUES

=====================================================================
*/


/*
============
SetKeyvalsDlgProc
============
*/
INT_PTR CALLBACK SetKeyvalsDlgProc(
	HWND	hwndDlg,// handle to dialog box
	UINT	uMsg,	// message
	WPARAM	wParam,	// first message parameter
	LPARAM	lParam 	// second message parameter
)
{
	char	szKey[256];
	char	szValue[256];
	char	szStart[4];
	int		prefix;
	HWND	h;

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
	{
	case WM_INITDIALOG:
		h = GetDlgItem(hwndDlg, IDC_EDIT_SETKVKEY);
		SetFocus(h);
		return FALSE;

	case WM_COMMAND:
		switch (LOWORD(wParam))
		{

		case IDAPPLY:
			GetDlgItemText(hwndDlg, IDC_EDIT_SETKVKEY, szKey, 256);
			GetDlgItemText(hwndDlg, IDC_EDIT_SETKVVALUE, szValue, 256);
			prefix = SendDlgItemMessage(hwndDlg, IDC_CHECK_SETKVINCR, BM_GETCHECK, 0, 0);
			GetDlgItemText(hwndDlg, IDC_EDIT_SETKVSTART, szStart, 4);

			if (prefix)
			{
				if (!szStart[0])
				{
					Theme::Message(hwndDlg, "No starting number or letter specified", "SlipgateEd: Error", MB_ICONERROR | MB_OK);
					return TRUE;
				}
				Modify::SetKeyValueSeries(szKey, szValue, szStart);
			}
			else
			{
				Modify::SetKeyValue(szKey, szValue);
			}
			return TRUE;

		case IDCLOSE:
			EndDialog(hwndDlg, 0);
			g_hwndSetKeyvalsDlg = NULL;
			return TRUE;

		case IDC_EDIT_SETKVSTART:
		{
			int farts = HIWORD(wParam);
			if (farts == EN_CHANGE)
			{
				GetDlgItemText(hwndDlg, IDC_EDIT_SETKVSTART, szStart, 4);
				if (szStart[0])
					SendDlgItemMessage(hwndDlg, IDC_CHECK_SETKVINCR, BM_SETCHECK, 1, 0);
			}
			return FALSE;
		}
		}
	}
	return FALSE;
}
/*
============
DoSetKeyValues
============
*/
void DoSetKeyValues()
{
	if (g_hwndSetKeyvalsDlg)
	{
		SetFocus(g_hwndSetKeyvalsDlg);
		return;
	}

	g_hwndSetKeyvalsDlg = CreateDialog(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_SETKEYVALUES), g_hwndMain, SetKeyvalsDlgProc);
	ShowWindow(g_hwndSetKeyvalsDlg, SW_SHOW);
}


// =======================================================

INT_PTR CALLBACK ImportOptionsDlgProc(
	HWND	hwndDlg,// handle to dialog box
	UINT	uMsg,	// message
	WPARAM	wParam,	// first message parameter
	LPARAM	lParam 	// second message parameter
)
{
	int out = 0;

	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
	{
	case WM_INITDIALOG:
		EnableWindow(GetDlgItem(hwndDlg, IDC_RADIO_WKM_ADD), 0);
		EnableWindow(GetDlgItem(hwndDlg, IDC_RADIO_WKM_OVERWRITE), 0);
		SendDlgItemMessage(hwndDlg, IDC_RADIO_WKM_ADD, BM_SETCHECK, 1, 0);
		return TRUE;

	case WM_CLOSE:
		EndDialog(hwndDlg, 0);
		return TRUE;

	case WM_COMMAND:
		if (HIWORD(wParam) == BN_CLICKED)
		{
			switch (LOWORD(wParam))
			{
			case IDC_CHECK_WKV:
			{
				bool on = (SendDlgItemMessage(hwndDlg, IDC_CHECK_WKV, BM_GETCHECK, 0, 0) != 0);
				EnableWindow(GetDlgItem(hwndDlg, IDC_RADIO_WKM_ADD), on);
				EnableWindow(GetDlgItem(hwndDlg, IDC_RADIO_WKM_OVERWRITE), on);
				return TRUE;
			}
			case IDOK:
				if (SendDlgItemMessage(hwndDlg, IDC_CHECK_WKV, BM_GETCHECK, 0, 0) != 0) out += 1;
				if (SendDlgItemMessage(hwndDlg, IDC_CHECK_WAD, BM_GETCHECK, 0, 0) != 0) out += 2;
				if (SendDlgItemMessage(hwndDlg, IDC_CHECK_TARGETS, BM_GETCHECK, 0, 0) != 0) out += 4;
				if (SendDlgItemMessage(hwndDlg, IDC_RADIO_WKM_OVERWRITE, BM_GETCHECK, 0, 0) != 0) out += 8;
				EndDialog(hwndDlg, out);
				return TRUE;
			case IDCANCEL:
				EndDialog(hwndDlg, -1);
				return TRUE;
			}
		}
	}
	return FALSE;
}

bool ImportOptionsDialog(CmdImportMap *cmdIM)
{
	int result = DialogBoxParamA(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_IMPORT), g_hwndMain, ImportOptionsDlgProc, 0L);

	if (result < 0)
		return false;

	if (result & 1)
	{
		if (result & 8)
			cmdIM->MergeWorldKeys(CmdImportMap::KVM_OVERWRITE);
		else
			cmdIM->MergeWorldKeys(CmdImportMap::KVM_ADD);
	}
	if (result & 2)
		cmdIM->MergeWads(true);
	if (result & 4)
		cmdIM->AdjustTargets(true);

	return true;
}

