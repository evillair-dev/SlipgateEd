//==============================
//	win_dlg.c
//==============================

#include "pre.h"
#include "qe3.h"
#include "win_dlg.h"
#include "Keys.h"
#include "ExtCmd.h"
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

// Help > Key Commands. Keys come from the table in Keys.cpp; "key" is only for mouse actions and keys inside a tool
struct KeyRow
{
	const char *key;		// without a text: a heading
	const char *text;
	std::vector<int> cmds;
	bool all;				// every key of the command, not just the first
};
static const int EXT_KEYS = -1;		// here come the commands registered through ExtCmd.h

static const KeyRow s_keyRows[] =
{
	{ "File" },
	{ nullptr, "New map", { ID_FILE_NEW } },
	{ nullptr, "Open", { ID_FILE_OPEN } },
	{ nullptr, "Save", { ID_FILE_SAVE } },
	{ nullptr, "Save as", { ID_FILE_SAVEAS } },
	{ nullptr, "Export selection", { ID_SELECTION_EXPORTMAP } },
	{ nullptr, "Find brush or entity", { ID_EDIT_FINDBRUSH } },
	{ nullptr, "Build and run", { ID_MISC_BUILD } },
	{ nullptr, "Build settings", { ID_MISC_BUILDSETTINGS } },
	{ nullptr, "Compile only", { ID_MISC_COMPILEONLY } },
	{ nullptr, "Live lighting", { ID_VIEW_LIGHTPREVIEW } },
	{ nullptr, ".LIT preview", { ID_FILE_QUICKLIGHT } },
	{ "Panels and Info" },
	{ nullptr, "Entities", { ID_VIEW_ENTITY } },
	{ nullptr, "Layers", { ID_VIEW_LEVEL } },
	{ nullptr, "Textures", { ID_VIEW_TEXTURE } },
	{ nullptr, "Surfaces", { ID_TEXTURES_INSPECTOR } },
	{ nullptr, "Console", { ID_VIEW_CONSOLE } },
	{ nullptr, "Top / Front / Side view", { ID_VIEW_TOGGLE_XY, ID_VIEW_TOGGLE_XZ, ID_VIEW_TOGGLE_YZ } },
	{ nullptr, "Z view", { ID_VIEW_TOGGLE_Z } },
	{ nullptr, "Map info", { ID_EDIT_MAPINFO } },
	{ nullptr, "Outliner (F2 in it: rename)", { ID_EDIT_ENTITYINFO } },
	{ nullptr, "Preferences", { ID_EDIT_PREFERENCES } },
	{ nullptr, "Toggle size info", { ID_VIEW_SHOWSIZEINFO } },
	{ "Views" },
	{ nullptr, "Cycle view under mouse", { ID_VIEW_NEXTVIEW } },
	{ nullptr, "Swap grid and camera", { ID_VIEW_SWAPGRIDCAM } },
	{ nullptr, "Drag faces mode", { ID_SELECTION_DRAGFACES } },
	{ nullptr, "Frame selection or map (2D, Z)", { ID_VIEW_FRAME } },
	{ nullptr, "Center views on selection", { ID_VIEW_CENTERONSELECTION } },
	{ nullptr, "Level camera", { ID_VIEW_CENTER } },
	{ nullptr, "Grid zoom 100%", { ID_VIEW_100 } },
	{ nullptr, "Grid zoom in", { ID_VIEW_ZOOMIN } },
	{ nullptr, "Z zoom 100%", { ID_VIEW_Z100 } },
	{ nullptr, "Z zoom in / out", { ID_VIEW_ZZOOMIN, ID_VIEW_ZZOOMOUT } },
	{ nullptr, "Cubic clipping", { ID_VIEW_CUBICCLIP } },
	{ nullptr, "Clip range nearer / farther", { ID_VIEW_CUBICCLIPNEARER, ID_VIEW_CUBICCLIPFARTHER } },
	{ "Camera" },
	{ nullptr, "Forward / back", { K_CAMFORWARD, K_CAMBACK } },
	{ nullptr, "Turn", { K_CAMTURNLEFT, K_CAMTURNRIGHT } },
	{ nullptr, "Look up / down", { K_CAMLOOKUP, K_CAMLOOKDOWN } },
	{ nullptr, "Move up / down", { K_CAMUP, K_CAMDOWN } },
	{ nullptr, "Strafe left / right", { K_CAMLEFT, K_CAMRIGHT } },
	{ nullptr, "Floor above / below", { ID_VIEW_UPFLOOR, ID_VIEW_DOWNFLOOR } },
	{ "Grid" },
	{ nullptr, "Grid size 1-256", { ID_GRID_1, ID_GRID_2, ID_GRID_4, ID_GRID_8, ID_GRID_16, ID_GRID_32, ID_GRID_64, ID_GRID_128, ID_GRID_256 } },
	{ nullptr, "Grid smaller / larger (down to 0.125)", { ID_GRID_DECREASE, ID_GRID_INCREASE } },
	{ nullptr, "Show grid", { ID_GRID_TOGGLE } },
	{ nullptr, "Show grid on faces", { ID_VIEW_SHOWFACEGRID } },
	{ "Editing" },
	{ nullptr, "Undo / redo", { ID_EDIT_UNDO, ID_EDIT_REDO } },
	{ nullptr, "Cut / copy / paste", { ID_EDIT_CUT, ID_EDIT_COPY, ID_EDIT_PASTE } },
	{ nullptr, "Paste at pointer", { ID_EDIT_PASTEATPOINTER } },
	{ "Space + drag", "Clone (see Preferences)" },
	{ nullptr, "Clone Array: copies with a move and turn", { ID_SELECTION_ARRAY } },
	{ nullptr, "Repeat the last move, rotate or clone", { ID_SELECTION_REPEAT } },
	{ nullptr, "Working pivot under the mouse (Esc clears)", { K_PIVOT } },
	{ nullptr, "Delete", { ID_SELECTION_DELETE }, true },
	{ nullptr, "Nudge by grid", { ID_NUDGE_UP, ID_NUDGE_DOWN, ID_NUDGE_LEFT, ID_NUDGE_RIGHT } },
	{ nullptr, "Drop to floor", { ID_SELECTION_DROPTOFLOOR } },
	{ nullptr, "Drop lift (func_plat) to floor", { ID_SELECTION_DROPLIFT } },
	{ "Wheel on Value", "Step an entity number" },
	{ nullptr, "Flip (view under mouse)", { ID_SELECTION_FLIPVIEW } },
	{ nullptr, "Rotate (view under mouse)", { ID_SELECTION_ROTATEVIEW } },
	{ nullptr, "Rotate 45 (view under mouse)", { K_ROT45 } },
	{ nullptr, "Rotate -45", { K_ROTM45 } },
	{ nullptr, "Snap selection to grid", { ID_SELECTION_SNAPTOGRID } },
	{ "Ctrl+Shift+drag", "Extrude faces (3D) or an edge (2D)" },
	{ nullptr, "Move / rotate gizmo (if enabled in Preferences)", { K_GIZMO } },
	{ "Shift+drag gizmo", "Drag a copy (move or rotate); the original stays" },
	{ nullptr, "Arbitrary rotation", { ID_SELECTION_ARBITRARYROTATION } },
	{ "Right-click > Prefabs", "Insert a saved prefab at the cursor" },
	{ "Textures > Select", "Similar faces: texture, facing, size" },
	{ "RMB filter icon", "Its texture / func_detail on the selection, or back" },
	{ "Ctrl+Shift+RMB detail icon", "func_group, or back" },
	{ "Brushes and Entities" },
	{ nullptr, "Draw brushes tool", { ID_TOOLS_DRAWBRUSHESTOOL } },
	{ nullptr, "Clip tool", { ID_SELECTION_CLIPPER } },
	{ "J", "Inward bevel (in clip tool)" },
	{ nullptr, "Clip / create drawn brush", { ID_SELECTION_CLIPSELECTED } },
	{ nullptr, "Split", { ID_SELECTION_SPLITSELECTED } },
	{ nullptr, "Flip clip side", { ID_SELECTION_FLIPCLIP } },
	{ nullptr, "Vertex mode", { ID_SELECTION_DRAGVERTICES } },
	{ nullptr, "Edge mode", { ID_SELECTION_DRAGEDGES } },
	{ nullptr, "Cone", { ID_BRUSH_CONE } },
	{ nullptr, "Sphere", { ID_BRUSH_SPHERE } },
	{ nullptr, "CSG merge", { ID_SELECTION_CSGMERGE }, true },
	{ nullptr, "CSG hollow", { ID_SELECTION_CSGHOLLOW } },
	{ nullptr, "CSG hollow, no overlap", { ID_SELECTION_CSGHOLLOWNOOVERLAP } },
	{ nullptr, "CSG subtract", { ID_SELECTION_CSGSUBTRACT } },
	{ nullptr, "Connect entities", { ID_SELECTION_CONNECT } },
	{ nullptr, "Move brush into entity", { ID_SELECTION_INSERTBRUSH } },
	{ nullptr, "Move brush to world", { ID_SELECTION_UNGROUPENTITY } },
	{ nullptr, "Entity color", { ID_MISC_SELECTENTITYCOLOR } },
	{ "Selection and Visibility" },
	{ nullptr, "Cancel / deselect", { ID_SELECTION_DESELECT } },
	{ nullptr, "Invert", { ID_SELECTION_INVERT } },
	{ nullptr, "Select all", { ID_SELECTION_SELECTALL } },
	{ nullptr, "Select all of type", { ID_SELECTION_SELECTALLTYPE } },
	{ nullptr, "Group selected objects", { ID_SELECTION_GROUP } },
	{ nullptr, "Ungroup", { ID_SELECTION_UNGROUP } },
	{ nullptr, "Rename groups", { ID_SELECTION_RENAMEGROUPS } },
	{ nullptr, "Matching texture", { ID_SELECTION_SELECTMATCHINGTEXTURES } },
	{ nullptr, "Matching key/value", { ID_SELECTION_SELECTMATCHINGKEYVALUE } },
	{ nullptr, "Select connected", { ID_SELECTION_SELECTCONNECTED } },
	{ nullptr, "Connected faces, same texture", { ID_SELECTION_CONNECTEDFACESTEX } },
	{ nullptr, "Grow / shrink face selection (Shift: any texture)", { ID_SELECTION_GROWFACES, ID_SELECTION_SHRINKFACES } },
	{ nullptr, "Complete tall", { ID_SELECTION_SELECTCOMPLETETALL } },
	{ nullptr, "Partial tall", { ID_SELECTION_SELECTPARTIALTALL } },
	{ nullptr, "Touching", { ID_SELECTION_SELECTTOUCHING } },
	{ nullptr, "Inside", { ID_SELECTION_SELECTINSIDE } },
	{ nullptr, "Hide selected", { ID_VIEW_HIDESHOW_HIDESELECTED } },
	{ nullptr, "Hide unselected", { ID_VIEW_HIDESHOW_HIDEUNSELECTED } },
	{ nullptr, "Show hidden", { ID_VIEW_HIDESHOW_SHOWHIDDEN } },
	{ nullptr, "Isolate selection", { ID_VIEW_ISOLATE } },
	{ nullptr, "Hide hidden handles (vertex modes)", { ID_VIEW_HIDEOCCLUDED } },
	{ nullptr, nullptr, { EXT_KEYS } },
	{ "Region" },
	{ nullptr, "Region off", { ID_REGION_OFF } },
	{ nullptr, "Region from brush", { ID_REGION_SETBRUSH } },
	{ nullptr, "Region from XY / YZ / XZ", { ID_REGION_SETXY, ID_REGION_SETYZ, ID_REGION_SETXZ } },
	{ "Texturing" },
	{ nullptr, "Texture lock", { ID_TEXTURES_LOCK } },
	{ nullptr, "Hide unused textures", { ID_TEXTURES_HIDEUNUSED } },
	{ nullptr, "Shift texture", { K_TEXUP, K_TEXDOWN, K_TEXLEFT, K_TEXRIGHT } },
	{ nullptr, "Scale texture", { K_TEXTALLER, K_TEXSHORTER, K_TEXWIDER, K_TEXNARROWER } },
	{ nullptr, "Rotate 1", { K_TEXROT1, K_TEXROTM1 } },
	{ nullptr, "Rotate 15", { K_TEXROT15, K_TEXROTM15 } },
	{ nullptr, "Find / replace textures", { ID_TEXTURES_REPLACEALL } },
	{ nullptr, "Auto Skip outside faces (camera inside the map)", { ID_TEXTURES_AUTOSKIP } },
	{ "Leaks" },
	{ nullptr, "Next / previous leak point", { ID_MISC_NEXTLEAKSPOT, ID_MISC_PREVIOUSLEAKSPOT } },
};

static std::string KeylistText()
{
	std::string out;
	for (const KeyRow &r : s_keyRows)
	{
		if (!r.cmds.empty() && r.cmds[0] == EXT_KEYS)
			out += Keys::ExtList();
		else if (!r.text)
			out += (out.empty() ? "" : "\r\n") + std::string(r.key) + "\r\n============\r\n";
		else
		{
			const std::string key = r.key ? r.key : r.all ? Keys::TextAll(r.cmds[0]) : Keys::TextOf(r.cmds);
			if (!key.empty())
				out += key + "\t" + r.text + "\r\n";
		}
	}

	// commands the list above doesn't have, which got a key in Preferences
	std::string more;
	if (!Keys::Current().empty())
	{
		for (const Keys::Command &c : Keys::Commands())
		{
			bool have = !Keys::Current().count(c.id) || Keys::Text(c.id).empty();
			for (const KeyRow &r : s_keyRows)
				have = have || std::find(r.cmds.begin(), r.cmds.end(), c.id) != r.cmds.end();
			if (!have && !Ext::Label(c.id))
				more += Keys::TextAll(c.id) + "\t" + c.name + "\r\n";
		}
	}
	if (!more.empty())
		out += "\r\nAdded in Preferences\r\n============\r\n" + more;
	return out + "\r\n";
}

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
		auto key = [](int cmd) {
			const std::string k = Keys::Text(cmd);
			return k.empty() ? k : " (" + k + ")";
		};
		SetDlgItemText(hwndDlg, IDC_EDIT_MOUSELIST, (std::string(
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
			"Ctrl+Shift+drag edge\tExtrude it out, or cut the brush\r\n"
			"LMB+Shift\tToggle select, drag to paint\r\n"
			"LMB+Shift+Alt\tCycle through brushes\r\n"
			"Shift+DblClick\tSelect whole entity\r\n"
			"RMB drag\tPan\r\n"
			"RMB click\tContext menu\r\n"
			"RMB+Ctrl\tZoom\r\n"
			"RMB+Shift drag\tRuler (length, deltas in console)\r\n"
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
			"\t(select several faces to pull them all)\r\n"
			"LMB+Shift+Alt\tCycle through brushes\r\n"
			"LMB+Ctrl+Shift\tSelect faces\r\n"
			"Ctrl+Shift+Alt+click\tFace and all touching faces with the same texture (3D)\r\n"
			"Shift+DblClick\tSelect whole entity / all faces\r\n"
			"RMB drag\tLook around\r\n"
			"RMB + W A S D\tFly\r\n"
			"RMB+Shift\tOrbit\r\n"
			"RMB+Ctrl\tStrafe\r\n"
			"\t(classic camera style: RMB drives)\r\n"
			"MMB\tPick texture, apply to selection\r\n"
			"MMB+Shift\tApply texture + alignment to face\r\n"
			"MMB+Ctrl\tApply texture + alignment to brush\r\n"
			"MMB+Ctrl+Shift\tApply texture name only to face\r\n"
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
			"Clip Tool") + key(ID_SELECTION_CLIPPER) + "\r\n"
			"============\r\n"
			"LMB\tPlace / drag clip point\r\n"
			"LMB+Alt drag\tQuick clip (or hold X)\r\n"
			"+Shift on release\tSplit instead\r\n"
			"Wheel over brush\tRound the cut (down = more)\r\n"
			"J\tInward bevel: curve the cut into the brush (Enter clips + groups)\r\n"
			"\r\n"
			"Draw Brushes Tool" + key(ID_TOOLS_DRAWBRUSHESTOOL) + "\r\n"
			"============\r\n"
			"LMB\tPlace / drag point (grid views)\r\n"
			"LMB+Shift\tAdd at other end\r\n"
			"DblClick\tCreate brush\r\n"
			"\r\n"
			"Vertex" + key(ID_SELECTION_DRAGVERTICES) + " / Edge" + key(ID_SELECTION_DRAGEDGES) + " Mode\r\n"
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
			"LMB drag to 3D\tApply name to face (Shift brush, Ctrl +alignment)\r\n"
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
			"Outliner" + key(ID_EDIT_ENTITYINFO) + "\r\n"
			"============\r\n"
			"LMB\tSelect (Ctrl / Shift for several)\r\n"
			"DblClick\tCentre the views on it\r\n"
			"F2\tRename\r\n"
			"\r\n"
			"Random Scatter (panel open)\r\n"
			"============\r\n"
			"Ctrl+Shift+click\tPick target faces\r\n"
			"\r\n"
		).c_str());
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
		SetDlgItemText(hwndDlg, IDC_EDIT_KEYLIST, KeylistText().c_str());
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

	return (Theme::Message(g_hwndMain, text, "Slipgate: Confirm Entity Creation", MB_OKCANCEL | MB_ICONQUESTION) == IDOK);
}

/*
============
CreateEntityDlg_Make
============
*/
static bool CreateEntityDlg_Make (EntClass *pec)
{
	return Entity::Create(pec);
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

	EntAddDlg_Run(bPointbased, bBrushbased, CreateEntityDlg_Make);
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
		SetDialogInt(hwndDlg, IDC_EDIT_TOTALTEXTURES, g_map.CountTextures());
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
					Theme::Message(hwndDlg, "No starting number or letter specified", "Slipgate: Error", MB_ICONERROR | MB_OK);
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

