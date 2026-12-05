//==============================
//	WndTexList.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "TextureGroup.h"
#include "TextureView.h"
#include "WndTexList.h"
#include "Theme.h"
#include "TextureTool.h"
#include <algorithm>

HWND g_hwndTexList;
static int	g_texListScroll;

#define TL_SIZEH	26		// size slider row on top
#define TL_TOGGLEH	30		// "Show all .wads" button under it
#define TL_TOP		(TL_SIZEH + TL_TOGGLEH)
#define TL_ROW		22
#define TL_SIZE_MIN	1		// slider steps of 25%: 25% .. 300%
#define TL_SIZE_MAX	12

enum { TLROW_ALL, TLROW_HEADER, TLROW_GROUP };
struct texListRow_t {
	int kind;
	std::string label;	// shown: the wad's file name without .wad
	std::string group;	// its TextureGroup name once loaded, else empty
	std::string path;	// full path, to load it from
	int count;
	bool inMap;			// in the map's wad key
};
static std::vector<texListRow_t> g_texRows;
static bool g_texShowAll = true;	// every wad in the folder, or just the map's

static std::string TexList_Base(const std::string &path)
{
	size_t slash = path.find_last_of("/\\");
	std::string base = slash == std::string::npos ? path : path.substr(slash + 1);
	for (char &c : base)
		c = (char)tolower((unsigned char)c);
	return base;
}

/*
==================
TexList_Scan

every .wad in the project's wad folder, plus any loaded one from elsewhere.
matched by file name, since the map's key may hold relative or full paths
==================
*/
static void TexList_Scan()
{
	g_texRows.clear();

	std::vector<std::string> inMap;
	if (g_texTool)
		for (const std::string &w : g_texTool->MapWads())
			inMap.push_back(TexList_Base(w));
	auto isInMap = [&](const std::string &base) { return std::find(inMap.begin(), inMap.end(), base) != inMap.end(); };
	auto loaded = [](const std::string &base) -> TextureGroup* {
		for (TextureGroup *tg : Textures::groups)
			if (TexList_Base(tg->name) == base)
				return tg;
		return nullptr;
	};

	std::vector<texListRow_t> wads;
	std::vector<std::string> seen;
	std::string dir = g_project.wadPath;
	if (!dir.empty() && dir.back() != '/' && dir.back() != '\\')
		dir.push_back('/');
	WIN32_FIND_DATAA fd;
	HANDLE h = dir.empty() ? INVALID_HANDLE_VALUE : FindFirstFileA((dir + "*.wad").c_str(), &fd);
	if (h != INVALID_HANDLE_VALUE)
	{
		do
		{
			if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
				continue;
			std::string base = TexList_Base(fd.cFileName);
			TextureGroup *tg = loaded(base);
			std::string label = fd.cFileName;
			label = label.substr(0, label.size() - 4);
			wads.push_back({ TLROW_GROUP, label, tg ? tg->name : "", dir + fd.cFileName, tg ? tg->numTextures : 0, isInMap(base) });
			seen.push_back(base);
		} while (FindNextFileA(h, &fd));
		FindClose(h);
	}
	for (TextureGroup *tg : Textures::groups)
	{
		std::string base = TexList_Base(tg->name);
		if (std::find(seen.begin(), seen.end(), base) != seen.end())
			continue;
		std::string label = base.size() > 4 ? base.substr(0, base.size() - 4) : base;
		wads.push_back({ TLROW_GROUP, label, tg->name, tg->name, tg->numTextures, isInMap(base) });
	}
	if (!g_texShowAll)	// just what the worldspawn's wad key lists
		wads.erase(std::remove_if(wads.begin(), wads.end(), [](const texListRow_t &r) { return !r.inMap; }), wads.end());
	std::sort(wads.begin(), wads.end(), [](const texListRow_t &a, const texListRow_t &b) {
		return _stricmp(a.label.c_str(), b.label.c_str()) < 0; });
	g_texRows.insert(g_texRows.end(), wads.begin(), wads.end());
}

static const std::vector<texListRow_t> &TexList_Rows() { return g_texRows; }

int WndTexList_Width(int sideWidth, int wanted)
{
	if (wanted <= 0)
		wanted = sideWidth * 2 / 5;
	return max(90, min(wanted, sideWidth - 160));	// leave the previews some room
}

/*
========================================================================

SIZE SLIDER

========================================================================
*/

static RECT TexList_Track(HWND wnd)
{
	RECT c;
	GetClientRect(wnd, &c);
	// short track between the label and the value
	int right = min((int)c.right - 52, (int)c.left + 48 + 110);
	RECT t = { c.left + 46, TL_SIZEH / 2 - 2, max((int)c.left + 70, right), TL_SIZEH / 2 + 2 };
	return t;
}

static int TexList_SizePos() { return min(max(TL_SIZE_MIN, (int)lroundf(g_vTexture.GetScale() * 4)), TL_SIZE_MAX); }

static int TexList_SizeX(HWND wnd, int pos)
{
	RECT t = TexList_Track(wnd);
	return t.left + (t.right - t.left) * (pos - TL_SIZE_MIN) / (TL_SIZE_MAX - TL_SIZE_MIN);
}

static void TexList_SetSizeFromX(HWND wnd, int x)
{
	RECT t = TexList_Track(wnd);
	int pos = TL_SIZE_MIN + (int)lroundf((x - t.left) * (TL_SIZE_MAX - TL_SIZE_MIN) / (float)max(1, (int)(t.right - t.left)));
	pos = min(max(TL_SIZE_MIN, pos), TL_SIZE_MAX);
	if (pos == TexList_SizePos())
		return;
	g_vTexture.SetSize(pos * 0.25f);
	WndMain_UpdateWindows(W_TEXTURE);
	InvalidateRect(wnd, NULL, FALSE);
}

/*
========================================================================

PAINT

========================================================================
*/

static RECT TexList_ListRect(HWND wnd)
{
	RECT c;
	GetClientRect(wnd, &c);
	c.top += TL_TOP;
	return c;
}

static RECT TexList_ToggleRect(HWND wnd)
{
	RECT c;
	GetClientRect(wnd, &c);
	RECT r = { c.left + 8, TL_SIZEH + 2, c.right - 8, TL_TOP - 4 };
	return r;
}

static HFONT TexList_Bold()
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

static void TexList_Paint(HWND wnd, HDC dc)
{
	RECT c;
	GetClientRect(wnd, &c);
	Theme::Fill(dc, c, Theme::Panel);
	SetBkMode(dc, TRANSPARENT);
	HGDIOBJ oldFont = SelectObject(dc, Theme::UIFont());

	// size slider: "Size", a short flat track, the value after it
	char pct[16];
	sprintf(pct, "%d%%", TexList_SizePos() * 25);
	RECT t = TexList_Track(wnd);
	RECT label = { c.left + 8, 0, t.left - 4, TL_SIZEH };
	SetTextColor(dc, Theme::Text);
	DrawTextA(dc, "Size", -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
	RECT value = { t.right + 10, 0, c.right - 4, TL_SIZEH };
	DrawTextA(dc, pct, -1, &value, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

	// "Show all .wads" toggle: lit up when on
	RECT tg = TexList_ToggleRect(wnd);
	Theme::Fill(dc, tg, g_texShowAll ? Theme::Hot : Theme::Button);
	Theme::Frame(dc, tg, g_texShowAll ? Theme::Accent : Theme::Edge);
	SetTextColor(dc, g_texShowAll ? Theme::Text : RGB(170, 172, 174));
	DrawTextA(dc, "Show all .wads", -1, &tg, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	int tx = TexList_SizeX(wnd, TexList_SizePos());
	Theme::Fill(dc, t, Theme::Field);
	RECT fill = { t.left, t.top, tx, t.bottom };
	Theme::Fill(dc, fill, Theme::Accent);
	RECT knob = { tx - 5, t.top - 6, tx + 5, t.bottom + 6 };
	Theme::Fill(dc, knob, RGB(200, 202, 205));
	Theme::Frame(dc, knob, Theme::Edge);

	RECT list = TexList_ListRect(wnd);
	Theme::Fill(dc, list, Theme::Field);
	int saved = SaveDC(dc);
	IntersectClipRect(dc, list.left, list.top, list.right, list.bottom);
	const std::vector<texListRow_t> &rows = TexList_Rows();
	const std::string &only = g_vTexture.OnlyGroup();
	for (int i = 0; i < (int)rows.size(); i++)
	{
		RECT row = { list.left, list.top + i * TL_ROW - g_texListScroll, list.right, list.top + (i + 1) * TL_ROW - g_texListScroll };
		if (row.bottom < list.top || row.top > list.bottom)
			continue;
		const texListRow_t &r = rows[i];
		bool picked = !r.group.empty() && r.group == only;
		if (picked)
		{
			Theme::Fill(dc, row, Theme::Button);
			RECT mark = { row.left, row.top, row.left + 3, row.bottom };
			Theme::Fill(dc, mark, Theme::Accent);
		}
		RECT text = { row.left + (r.kind == TLROW_GROUP ? 18 : 8), row.top, row.right - 6, row.bottom };
		if (r.kind == TLROW_HEADER)
		{
			RECT band = row;
			Theme::Fill(dc, band, Theme::Panel);
			SelectObject(dc, TexList_Bold());
			SetTextColor(dc, RGB(170, 172, 174));
			DrawTextA(dc, r.label.c_str(), -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
			continue;
		}
		SelectObject(dc, Theme::UIFont());
		if (r.kind == TLROW_GROUP)
		{
			// in the map: an orange dot. loaded: the count, right-aligned and dim
			if (r.inMap)
			{
				int cy = (row.top + row.bottom) / 2;
				RECT dot = { row.left + 7, cy - 2, row.left + 12, cy + 3 };
				Theme::Fill(dc, dot, Theme::Accent);
			}
		}
		// wads not loaded yet are dimmer: clicking one loads it to browse
		SetTextColor(dc, r.kind == TLROW_GROUP && r.group.empty() ? RGB(150, 152, 154) : Theme::Text);
		DrawTextA(dc, r.label.c_str(), -1, &text, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
	}
	RestoreDC(dc, saved);
	SelectObject(dc, oldFont);
}

static int TexList_RowAt(HWND wnd, POINT p)
{
	RECT list = TexList_ListRect(wnd);
	if (!PtInRect(&list, p))
		return -1;
	int i = (p.y - list.top + g_texListScroll) / TL_ROW;
	return i < (int)TexList_Rows().size() ? i : -1;
}

// the texture count shows as a tooltip, so the names get the whole width
static void TexList_CreateTip(HWND wnd)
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

static void TexList_ClampScroll(HWND wnd)
{
	RECT list = TexList_ListRect(wnd);
	int most = max(0, (int)TexList_Rows().size() * TL_ROW - (int)(list.bottom - list.top));
	g_texListScroll = max(0, min(g_texListScroll, most));
}

/*
========================================================================

WINDOW

========================================================================
*/

static LRESULT CALLBACK TexList_Proc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	static int hotRow = -1;
	switch (msg)
	{
	case WM_CREATE:
		TexList_CreateTip(wnd);
		return 0;
	case WM_NOTIFY:
	{
		NMHDR *nm = (NMHDR*)lParam;
		if (nm->code == TTN_GETDISPINFOA)
		{
			static char text[96];
			text[0] = 0;
			POINT p;
			GetCursorPos(&p);
			ScreenToClient(wnd, &p);
			int i = TexList_RowAt(wnd, p);
			if (i >= 0)
			{
				const texListRow_t &r = TexList_Rows()[i];
				if (r.group.empty())
					sprintf(text, "Not loaded: click to browse");
				else
					sprintf(text, "%d texture%s%s", r.count, r.count == 1 ? "" : "s", r.inMap ? ", in the map" : "");
			}
			((NMTTDISPINFOA*)lParam)->lpszText = text;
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
		HDC mem = CreateCompatibleDC(dc);
		HBITMAP bmp = CreateCompatibleBitmap(dc, max(1, (int)c.right), max(1, (int)c.bottom));
		HGDIOBJ oldBmp = SelectObject(mem, bmp);
		TexList_Paint(wnd, mem);
		BitBlt(dc, 0, 0, c.right, c.bottom, mem, 0, 0, SRCCOPY);
		SelectObject(mem, oldBmp);
		DeleteObject(bmp);
		DeleteDC(mem);
		EndPaint(wnd, &ps);
		return 0;
	}
	case WM_SIZE:
	{
		HWND tip = (HWND)GetWindowLongPtr(wnd, GWLP_USERDATA);
		if (tip)
		{
			TOOLINFOA ti = { sizeof(ti) };
			ti.hwnd = wnd;
			ti.uId = 1;
			GetClientRect(wnd, &ti.rect);
			SendMessageA(tip, TTM_NEWTOOLRECTA, 0, (LPARAM)&ti);
		}
		TexList_ClampScroll(wnd);
	}
		InvalidateRect(wnd, NULL, FALSE);
		return 0;
	case WM_LBUTTONDOWN:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		if (p.y < TL_SIZEH)
		{
			SetCapture(wnd);
			TexList_SetSizeFromX(wnd, p.x);
			return 0;
		}
		RECT tg = TexList_ToggleRect(wnd);
		if (PtInRect(&tg, p))
		{
			g_texShowAll = !g_texShowAll;
			Sys_RegistrySaveInfo("TexListAllWads", &g_texShowAll, sizeof(g_texShowAll));
			TexList_Scan();
			TexList_ClampScroll(wnd);
			InvalidateRect(wnd, NULL, FALSE);
			SetFocus(g_hwndMain);
			return 0;
		}
		if (p.y < TL_TOP)
			return 0;
		RECT list = TexList_ListRect(wnd);
		int i = (p.y - list.top + g_texListScroll) / TL_ROW;
		const std::vector<texListRow_t> &rows = TexList_Rows();
		if (i >= 0 && i < (int)rows.size() && rows[i].kind != TLROW_HEADER)
		{
			texListRow_t r = rows[i];	// a load rescans the rows
			if (r.kind == TLROW_GROUP && r.group.empty())
			{
				// load it to browse; it only joins the map's wad list once a texture from it is used
				Sys_BeginWait();
				Textures::MenuLoadWad(r.path);
				Sys_EndWait();
				r.group = r.path;
			}
			// clicking the picked wad again shows every loaded wad
			g_vTexture.SetOnlyGroup(r.group == g_vTexture.OnlyGroup() ? std::string() : r.group);
			TexList_Scan();
			WndMain_UpdateWindows(W_TEXTURE);
			InvalidateRect(wnd, NULL, FALSE);
		}
		SetFocus(g_hwndMain);	// hotkeys keep working
		return 0;
	}
	case WM_MOUSEMOVE:
	{
		if (GetCapture() == wnd)
			TexList_SetSizeFromX(wnd, (short)LOWORD(lParam));
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		int row = TexList_RowAt(wnd, p);
		if (row != hotRow)
		{
			hotRow = row;
			HWND tip = (HWND)GetWindowLongPtr(wnd, GWLP_USERDATA);
			if (tip)
				SendMessage(tip, TTM_POP, 0, 0);	// new text on the next hover
		}
		return 0;
	}
	case WM_LBUTTONUP:
		if (GetCapture() == wnd)
			ReleaseCapture();
		return 0;
	case WM_MOUSEWHEEL:
		g_texListScroll -= GET_WHEEL_DELTA_WPARAM(wParam) / WHEEL_DELTA * TL_ROW * 3;
		TexList_ClampScroll(wnd);
		InvalidateRect(wnd, NULL, FALSE);
		return 0;
	}
	return DefWindowProc(wnd, msg, wParam, lParam);
}

void WndTexList_Create()
{
	if (g_hwndTexList)
		return;
	WNDCLASSA wc = {};
	wc.lpfnWndProc = TexList_Proc;
	wc.hInstance = g_qeglobals.d_hInstance;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.lpszClassName = "EqdTexList";
	RegisterClassA(&wc);
	g_hwndTexList = CreateWindowExA(0, "EqdTexList", "", WS_CHILD | WS_CLIPSIBLINGS,
		0, 0, 100, 100, g_hwndMain, NULL, g_qeglobals.d_hInstance, NULL);
	long size = sizeof(g_texShowAll);
	Sys_RegistryLoadInfo("TexListAllWads", &g_texShowAll, &size);
	TexList_Scan();
}

void WndTexList_Refresh()
{
	if (!g_hwndTexList || !IsWindowVisible(g_hwndTexList))
		return;
	// a wad that went away can't stay picked
	const std::string &only = g_vTexture.OnlyGroup();
	if (!only.empty())
	{
		bool found = false;
		for (TextureGroup *tg : Textures::groups)
			found = found || tg->name == only;
		if (!found)
			g_vTexture.SetOnlyGroup("");
	}
	TexList_Scan();
	TexList_ClampScroll(g_hwndTexList);
	InvalidateRect(g_hwndTexList, NULL, FALSE);
}
