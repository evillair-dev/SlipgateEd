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
#include "WndTexture.h"
#include <algorithm>
#include "resource.h"
#include "IO.h"
#include "ImGuiHost.h"
#include "imgui/imgui.h"
#include "imgui/imgui_internal.h"

HWND g_hwndTexList;
bool g_texListHidden;
static int	g_texListScroll;

#define TL_TOP		0		// the controls moved to the strip across the tab (below)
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
static bool g_texAllTex = false;	// every wad in the folder loaded, so all their textures show at once
static void TexList_Scan();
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
	g_texRows.push_back({ TLROW_ALL, "All Textures", "", "", 0, false });	// every wad together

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
		std::string label = tg->fromBsp ? base : base.size() > 4 ? base.substr(0, base.size() - 4) : base;	// "e1m1.bsp" stays told apart from a wad
		wads.push_back({ TLROW_GROUP, label, tg->name, tg->name, tg->numTextures, isInMap(base) || tg->fromBsp });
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

static void TexList_ClampScroll(HWND wnd);

// load every wad of the wad folder so the browser shows all their textures together; off: back to the map's wads
static void TexList_SetAllTextures(bool on)
{
	if (on == g_texAllTex)
		return;
	g_texAllTex = on;
	Sys_BeginWait();
	if (on)
	{
		std::vector<std::string> todo;
		for (const texListRow_t &r : TexList_Rows())
			if (r.kind == TLROW_GROUP && r.group.empty() && !r.path.empty())
				todo.push_back(r.path);
		int n = 0;
		for (const std::string &path : todo)
		{
			WndMain_Status((std::string("Loading wads ") + std::to_string(++n) + " / " + std::to_string(todo.size())).c_str(), 0);
			Textures::MenuLoadWad(path);
		}
		g_vTexture.SetOnlyGroup("");	// every wad together
	}
	else
		Textures::MenuReloadAll();	// wads opened for browsing go, except ones the map uses
	Sys_EndWait();
	g_vTexture.Refresh();
	TexList_Scan();
	WndMain_UpdateWindows(W_TEXTURE);
}

// the eye's menu, opened under 'anchor' (client coordinates of 'owner')
static void TexList_ViewMenu(HWND owner, RECT anchor)
{
	HWND wnd = g_hwndTexList;
	enum { VM_SHOWALL = 1, VM_FIXED, VM_LIST };
	HMENU m = CreatePopupMenu();
	AppendMenuA(m, MF_STRING | (g_texShowAll ? MF_CHECKED : 0), VM_SHOWALL, "Show all .wads");
	AppendMenuA(m, MF_STRING | (g_vTexture.FixedSize() ? MF_CHECKED : 0), VM_FIXED, "Fixed Size");
	AppendMenuA(m, MF_STRING | (!g_texListHidden ? MF_CHECKED : 0), VM_LIST, "Show Wad List");
	// preview size lives here now: the strip's slider was cut off when the panel is narrow
	enum { VM_SIZE = 100 };	// + steps of 25%
	static const int sizes[] = { 1, 2, 3, 4, 6, 8, 12 };	// 25% .. 300%
	const int cur = min(max(TL_SIZE_MIN, (int)lroundf(g_vTexture.GetScale() * 4)), TL_SIZE_MAX);
	HMENU sizeMenu = CreatePopupMenu();
	for (int s : sizes)
	{
		char label[16];
		sprintf(label, "%d%%", s * 25);
		AppendMenuA(sizeMenu, MF_STRING, VM_SIZE + s, label);
		if (s == cur)
			CheckMenuRadioItem(sizeMenu, VM_SIZE + s, VM_SIZE + s, VM_SIZE + s, MF_BYCOMMAND);
	}
	AppendMenuA(m, MF_SEPARATOR, 0, NULL);
	AppendMenuA(m, MF_POPUP, (UINT_PTR)sizeMenu, "Preview Size");
	POINT p = { anchor.left, anchor.bottom };
	ClientToScreen(owner, &p);
	int cmd = TrackPopupMenu(m, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RETURNCMD | TPM_NONOTIFY, p.x, p.y, 0, owner, NULL);
	DestroyMenu(m);
	if (cmd == VM_SHOWALL)
	{
		g_texShowAll = !g_texShowAll;
		Sys_RegistrySaveInfo("TexListAllWads", &g_texShowAll, sizeof(g_texShowAll));
		TexList_Scan();
		TexList_ClampScroll(wnd);
	}
	else if (cmd == VM_FIXED)
	{
		g_vTexture.SetFixedSize(!g_vTexture.FixedSize());
		WndMain_UpdateWindows(W_TEXTURE);
	}
	else if (cmd > VM_SIZE && cmd <= VM_SIZE + TL_SIZE_MAX)
	{
		g_vTexture.SetSize((cmd - VM_SIZE) * 0.25f);
		WndMain_UpdateWindows(W_TEXTURE);
	}
	else if (cmd == VM_LIST)
	{
		g_texListHidden = !g_texListHidden;
		Sys_RegistrySaveInfo("TexListHidden", &g_texListHidden, sizeof(g_texListHidden));
		HWND holder = GetParent(wnd);	// the main window or the floating Textures frame: lay it out again
		RECT c;
		GetClientRect(holder, &c);
		SendMessage(holder, WM_SIZE, SIZE_RESTORED, MAKELPARAM(c.right, c.bottom));
		InvalidateRect(holder, NULL, TRUE);
	}
	InvalidateRect(wnd, NULL, FALSE);
	InvalidateRect(owner, NULL, FALSE);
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
		bool picked = r.kind == TLROW_ALL ? g_texAllTex : (!r.group.empty() && r.group == only && !g_texAllTex);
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
		if (p.y < TL_TOP)
			return 0;
		RECT list = TexList_ListRect(wnd);
		int i = (p.y - list.top + g_texListScroll) / TL_ROW;
		const std::vector<texListRow_t> &rows = TexList_Rows();
		if (i >= 0 && i < (int)rows.size() && rows[i].kind != TLROW_HEADER)
		{
			texListRow_t r = rows[i];	// a load rescans the rows
			if (r.kind == TLROW_ALL)
			{
				TexList_SetAllTextures(!g_texAllTex);
				InvalidateRect(wnd, NULL, FALSE);
				SetFocus(g_hwndMain);
				return 0;
			}
			g_texAllTex = false;	// a wad picked: only its textures (the others stay loaded until Reset Wads)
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
	g_hwndTexList = CreateWindowExA(0, "EqdTexList", "", WS_CHILD | WS_CLIPSIBLINGS | WS_BORDER,	// thin frame like the Entities boxes
		0, 0, 100, 100, g_hwndMain, NULL, g_qeglobals.d_hInstance, NULL);
	long size = sizeof(g_texShowAll);
	Sys_RegistryLoadInfo("TexListAllWads", &g_texShowAll, &size);
	size = sizeof(g_texListHidden);
	Sys_RegistryLoadInfo("TexListHidden", &g_texListHidden, &size);
	TexList_Scan();
}

void WndTexList_GetMapState(std::map<std::string, std::string> &kv)
{
	kv["tex.size"] = std::to_string(g_vTexture.GetScale());
	kv["tex.fixed"] = g_vTexture.FixedSize() ? "1" : "0";
	kv["tex.usage"] = g_vTexture.SortByUsage() ? "1" : "0";
	kv["tex.grouped"] = g_vTexture.Grouped() ? "1" : "0";
	kv["tex.used"] = g_cfgUI.HideUnusedTextures ? "1" : "0";
	kv["tex.allwads"] = g_texShowAll ? "1" : "0";
	kv["tex.alltex"] = g_texAllTex ? "1" : "0";
	kv["tex.wad"] = g_vTexture.OnlyGroup();
}

void WndTexList_SetMapState(const std::map<std::string, std::string> &kv)
{
	auto get = [&](const char *k) -> const std::string* {
		auto it = kv.find(k);
		return it == kv.end() ? nullptr : &it->second;
	};
	const std::string *v;
	if ((v = get("tex.size")) && !v->empty())
		g_vTexture.SetSize((float)atof(v->c_str()));
	if ((v = get("tex.fixed")))
		g_vTexture.SetFixedSize(*v == "1");
	if ((v = get("tex.usage")) && g_vTexture.SortByUsage() != (*v == "1"))
		g_vTexture.SetSortByUsage(*v == "1");
	if ((v = get("tex.grouped")) && g_vTexture.Grouped() != (*v == "1"))
		g_vTexture.ToggleGrouped();
	if ((v = get("tex.used")))
		g_cfgUI.HideUnusedTextures = *v == "1";
	if ((v = get("tex.allwads")))
		g_texShowAll = *v == "1";
	if ((v = get("tex.alltex")) && (*v == "1") != g_texAllTex)
		TexList_SetAllTextures(*v == "1");
	std::string wad;
	if ((v = get("tex.wad")))
		wad = *v;
	if (!wad.empty())
	{	// browsed but not in the map's list: load it again, if it's still there
		bool loaded = false;
		for (TextureGroup *tg : Textures::groups)
			loaded = loaded || tg->name == wad;
		const bool bsp = wad.size() > 4 && !_stricmp(wad.c_str() + wad.size() - 4, ".bsp");	// textures from a .bsp: not reloaded here
		if (!loaded && !bsp && IO::FileExists(wad))
		{
			Textures::MenuLoadWad(wad);
			for (TextureGroup *tg : Textures::groups)
				loaded = loaded || tg->name == wad;
		}
		if (!loaded)
			wad.clear();
	}
	g_vTexture.SetOnlyGroup(wad);
	g_vTexture.Refresh();
	if (g_wndTexture)
		g_wndTexture->RefreshButtons();
	TexList_Scan();
	if (g_hwndTexList)
		InvalidateRect(g_hwndTexList, NULL, FALSE);
	if (g_hwndTexStrip)
		InvalidateRect(g_hwndTexStrip, NULL, FALSE);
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
	if (g_hwndTexStrip)
		InvalidateRect(g_hwndTexStrip, NULL, FALSE);
}

/*
========================================================================

CONTROL STRIP

one row across the whole Textures tab: view menu, find/replace and reload
icons, the browser's sort and filter toggles, the size slider and search.
icons are drawn smooth from shapes, in grey; orange only marks what's on
========================================================================
*/

HWND g_hwndTexStrip;
static HWND g_texStripSearch;
static int g_texStripHot = -1;
static bool g_texStripSyncing;	// copying the search text, not typing it

enum { TS_EYE, TS_FIND, TS_RELOAD, TS_USAGE, TS_GROUP, TS_USED, TS_SIZE, TS_COUNT };
static const char *tsLabels[TS_COUNT] = { "", "", "", "Usage", "Group", "Used", "" };
static const char *tsTips[TS_COUNT] = { "View options", "Find / Replace texture", "Reset wads (back to the map's own)",
	"Sort by how often each is used (off: by name)", "Group by wad", "Show only textures used in the map", "Preview size" };

// where each control sits; the search box takes what's left
static void TexStrip_Layout(HWND wnd, RECT rc[TS_COUNT], RECT &search)
{
	RECT c;
	GetClientRect(wnd, &c);
	int x = 4, top = (TEXSTRIP_H - 24) / 2;
	HDC dc = GetDC(wnd);
	HGDIOBJ old = SelectObject(dc, Theme::UIFont());
	for (int i = 0; i < TS_COUNT; i++)
	{
		int w = 26;
		if (i == TS_EYE) w = 34;	// room for its menu arrow
		else if (i >= TS_USAGE && i <= TS_USED)
		{
			SIZE s;
			GetTextExtentPoint32A(dc, tsLabels[i], (int)strlen(tsLabels[i]), &s);
			w = s.cx + 16;
		}
		else if (i == TS_SIZE)
		{	// moved to the eye menu (Preview Size): no slot on the strip
			rc[i] = { x, top, x, top };
			continue;
		}
		if (i == TS_USAGE)
			x += 9;	// a divider before each group
		rc[i] = { x, top, x + w, top + 24 };
		x += w + 2;
	}
	SelectObject(dc, old);
	ReleaseDC(wnd, dc);
	search = { x + 9, top, max(x + 9 + 40, (int)c.right - 6), top + 24 };	// unused: search moved to the bottom bar
}

static bool TexStrip_On(int i)
{
	switch (i)
	{
	case TS_USAGE:	return g_vTexture.SortByUsage();
	case TS_GROUP:	return g_vTexture.Grouped();
	case TS_USED:	return g_cfgUI.HideUnusedTextures != 0;
	}
	return false;
}

// size slider inside its slot
static RECT TexStrip_Track(const RECT &slot)
{
	RECT t = { slot.left + 36, (slot.top + slot.bottom) / 2 - 2, slot.right - 40, (slot.top + slot.bottom) / 2 + 2 };
	return t;
}
static int TexStrip_SizePos() { return min(max(TL_SIZE_MIN, (int)lroundf(g_vTexture.GetScale() * 4)), TL_SIZE_MAX); }
static int TexStrip_SizeX(const RECT &t, int pos) { return t.left + (t.right - t.left) * (pos - TL_SIZE_MIN) / (TL_SIZE_MAX - TL_SIZE_MIN); }

static void TexStrip_SetSizeFromX(HWND wnd, int x)
{
	RECT rc[TS_COUNT], search;
	TexStrip_Layout(wnd, rc, search);
	RECT t = TexStrip_Track(rc[TS_SIZE]);
	int pos = TL_SIZE_MIN + (int)lroundf((x - t.left) * (TL_SIZE_MAX - TL_SIZE_MIN) / (float)max(1, (int)(t.right - t.left)));
	pos = min(max(TL_SIZE_MIN, pos), TL_SIZE_MAX);
	if (pos == TexStrip_SizePos())
		return;
	g_vTexture.SetSize(pos * 0.25f);
	WndMain_UpdateWindows(W_TEXTURE);
	InvalidateRect(wnd, NULL, FALSE);
}

//	smooth icons: each is a distance function (pixels, negative inside), and a
//	pixel's coverage is how far its center sits inside the shape

static float TS_Seg(float px, float py, float ax, float ay, float bx, float by)
{
	float dx = bx - ax, dy = by - ay;
	float t = ((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy);
	t = t < 0 ? 0 : t > 1 ? 1 : t;
	return hypotf(px - ax - t * dx, py - ay - t * dy);
}

// filled triangle, points in either winding
static float TS_Tri(float px, float py, const float *v)
{
	float area = (v[2] - v[0]) * (v[5] - v[1]) - (v[3] - v[1]) * (v[4] - v[0]);
	float s = area < 0 ? -1.0f : 1.0f, d = -1e9f;
	for (int i = 0; i < 3; i++)
	{
		float ax = v[i * 2], ay = v[i * 2 + 1], bx = v[(i * 2 + 2) % 6], by = v[(i * 2 + 3) % 6];
		float ex = bx - ax, ey = by - ay, len = hypotf(ex, ey);
		float e = s * ((px - ax) * ey - (py - ay) * ex) / len;	// > 0 outside this edge
		d = max(d, e);
	}
	return d;
}

static float TS_IconDist(int icon, float x, float y)
{
	const float w = 0.8f;	// half the line width
	switch (icon)
	{
	case TS_EYE:
	{	// almond outline where two circles cross, and a round pupil
		float d1 = hypotf(x - 10, y - 16.5f) - 10.5f, d2 = hypotf(x - 10, y - 3.5f) - 10.5f;
		float lid = fabsf(max(d1, d2)) - w;
		float pupil = hypotf(x - 10, y - 10) - 3.0f;
		return min(lid, pupil);
	}
	case TS_FIND:
	{	// lens and handle
		float lens = fabsf(hypotf(x - 8.5f, y - 8.5f) - 5.3f) - w;
		float handle = TS_Seg(x, y, 12.5f, 12.5f, 16.5f, 16.5f) - 1.3f;
		return min(lens, handle);
	}
	case TS_RELOAD:
	{	// two arcs chasing each other round, each with an arrowhead
		const float cx = 10, cy = 10, r = 6.2f, pi = 3.14159265f;
		float a = atan2f(y - cy, x - cx);
		if (a < 0) a += 2 * pi;
		auto inArc = [&](float a0, float a1) { return a >= a0 && a <= a1; };
		float ring = fabsf(hypotf(x - cx, y - cy) - r) - w;
		float d = 1e9f;
		const float arcs[2][2] = { { 0.35f, 2.75f }, { 0.35f + pi, 2.75f + pi } };
		for (int k = 0; k < 2; k++)
		{
			float a0 = arcs[k][0], a1 = arcs[k][1];
			if (inArc(a0, a1))
				d = min(d, ring);
			else
			{	// round ends
				d = min(d, hypotf(x - cx - r * cosf(a0), y - cy - r * sinf(a0)) - w);
				d = min(d, hypotf(x - cx - r * cosf(a1), y - cy - r * sinf(a1)) - w);
			}
			// arrowhead at the arc's far end, pointing on round
			float ex = cx + r * cosf(a1), ey = cy + r * sinf(a1);
			float tx = -sinf(a1), ty = cosf(a1), nx = cosf(a1), ny = sinf(a1);
			float tri[6] = { ex + tx * 3.2f, ey + ty * 3.2f, ex + nx * 3.0f - tx * 0.6f, ey + ny * 3.0f - ty * 0.6f,
				ex - nx * 3.0f - tx * 0.6f, ey - ny * 3.0f - ty * 0.6f };
			d = min(d, TS_Tri(x, y, tri));
		}
		return d;
	}
	}
	return 1e9f;
}

static void TexStrip_DrawIcon(HDC dc, int icon, const RECT &r, COLORREF bg, COLORREF fg)
{
	int ox = r.left + 3, oy = r.top + 2;
	for (int y = 0; y < 20; y++)
		for (int x = 0; x < 20; x++)
		{
			// 2x2 samples for smoother edges
			float cov = 0;
			for (int s = 0; s < 4; s++)
			{
				float d = TS_IconDist(icon, x + 0.25f + 0.5f * (s & 1), y + 0.25f + 0.5f * (s >> 1));
				cov += min(max(0.5f - d * 2, 0.0f), 1.0f);
			}
			cov *= 0.25f;
			if (cov <= 0.01f)
				continue;
			SetPixelV(dc, ox + x, oy + y, RGB(
				GetRValue(bg) + (int)((GetRValue(fg) - GetRValue(bg)) * cov),
				GetGValue(bg) + (int)((GetGValue(fg) - GetGValue(bg)) * cov),
				GetBValue(bg) + (int)((GetBValue(fg) - GetBValue(bg)) * cov)));
		}
}

static void TexStrip_Paint(HWND wnd, HDC dc)
{
	RECT c;
	GetClientRect(wnd, &c);
	Theme::Fill(dc, c, Theme::Panel);
	RECT under = { c.left, c.bottom - 1, c.right, c.bottom };
	Theme::Fill(dc, under, Theme::Edge);
	SetBkMode(dc, TRANSPARENT);
	HGDIOBJ oldFont = SelectObject(dc, Theme::UIFont());

	RECT rc[TS_COUNT], search;
	TexStrip_Layout(wnd, rc, search);
	const COLORREF grey = RGB(190, 192, 195), bright = RGB(235, 236, 238);
	for (int i = 0; i < TS_COUNT; i++)
	{
		RECT r = rc[i];
		if (i == TS_SIZE)
			continue;	// in the eye menu now
		bool hot = i == g_texStripHot, on = TexStrip_On(i);
		if (i == TS_USAGE)
		{	// divider before the group
			RECT div = { r.left - 6, r.top + 4, r.left - 5, r.bottom - 4 };
			Theme::Fill(dc, div, Theme::Edge);
		}
		if (hot || on)
			Theme::Fill(dc, r, hot ? Theme::Hot : Theme::Button);
		if (on)
		{	// orange only for what's switched on
			RECT line = { r.left, r.bottom - 2, r.right, r.bottom };
			Theme::Fill(dc, line, Theme::Accent);
		}
		if (i <= TS_RELOAD)
		{
			TexStrip_DrawIcon(dc, i, r, hot ? Theme::Hot : Theme::Panel, hot ? bright : grey);
			if (i == TS_EYE)
			{	// small arrow: it opens a menu
				int ax = r.right - 6, ay = (r.top + r.bottom) / 2 + 1;
				for (int k = 0; k < 3; k++)
				{
					RECT l = { ax - 2 + k, ay + k, ax + 3 - k, ay + k + 1 };
					Theme::Fill(dc, l, hot ? bright : grey);
				}
			}
		}
		else if (i <= TS_USED)
		{
			SetTextColor(dc, on || hot ? Theme::Text : RGB(160, 162, 164));
			DrawTextA(dc, tsLabels[i], -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
		}
		else
		{	// size: label, flat track, value
			char pct[16];
			sprintf(pct, "%d%%", TexStrip_SizePos() * 25);
			RECT t = TexStrip_Track(r);
			RECT label = { r.left, r.top, t.left - 4, r.bottom };
			SetTextColor(dc, RGB(160, 162, 164));
			DrawTextA(dc, "Size", -1, &label, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
			RECT value = { t.right + 6, r.top, r.right, r.bottom };
			DrawTextA(dc, pct, -1, &value, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
			int tx = TexStrip_SizeX(t, TexStrip_SizePos());
			Theme::Fill(dc, t, Theme::Field);
			RECT fill = { t.left, t.top, tx, t.bottom };
			Theme::Fill(dc, fill, Theme::Accent);
			RECT knob = { tx - 4, t.top - 5, tx + 4, t.bottom + 5 };
			Theme::Fill(dc, knob, grey);
		}
	}
	SelectObject(dc, oldFont);
}

static int TexStrip_At(HWND wnd, POINT p)
{
	RECT rc[TS_COUNT], search;
	TexStrip_Layout(wnd, rc, search);
	for (int i = 0; i < TS_COUNT; i++)
		if (PtInRect(&rc[i], p))
			return i;
	return -1;
}

static LRESULT CALLBACK TexStrip_Proc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_CREATE:
	{
		TexList_CreateTip(wnd);
		return 0;
	}
	case WM_NOTIFY:
		if (((NMHDR*)lParam)->code == TTN_GETDISPINFOA)
		{
			POINT p;
			GetCursorPos(&p);
			ScreenToClient(wnd, &p);
			int i = TexStrip_At(wnd, p);
			((NMTTDISPINFOA*)lParam)->lpszText = (LPSTR)(i >= 0 ? tsTips[i] : "");
			return 0;
		}
		break;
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
		TexStrip_Paint(wnd, mem);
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
		InvalidateRect(wnd, NULL, FALSE);
		return 0;
	}
	case WM_LBUTTONDOWN:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		RECT rc[TS_COUNT], search;
		TexStrip_Layout(wnd, rc, search);
		int i = TexStrip_At(wnd, p);
		switch (i)
		{
		case TS_EYE:
			TexList_ViewMenu(wnd, rc[TS_EYE]);
			break;
		case TS_FIND:
			if (g_texTool)
				g_texTool->FindTextureDialog();
			return 0;
		case TS_RELOAD:
			SendMessage(g_hwndMain, WM_COMMAND, ID_TEXTURES_RELOAD, 0);
			WndTexList_Refresh();
			break;
		case TS_USAGE: case TS_GROUP: case TS_USED:
			// the browser's buttons do the work
			if (g_wndTexture)
				SendMessage(g_wndTexture->wHwnd, WM_COMMAND, MAKEWPARAM(100 + TEXBTN_USAGE + i - TS_USAGE, BN_CLICKED), 0);
			break;
		case TS_SIZE:
			SetCapture(wnd);
			TexStrip_SetSizeFromX(wnd, p.x);
			return 0;
		default:
			return 0;
		}
		InvalidateRect(wnd, NULL, FALSE);
		SetFocus(g_hwndMain);	// hotkeys keep working
		return 0;
	}
	case WM_MOUSEMOVE:
	{
		if (GetCapture() == wnd)
			TexStrip_SetSizeFromX(wnd, (short)LOWORD(lParam));
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		int i = TexStrip_At(wnd, p);
		if (i != g_texStripHot)
		{
			g_texStripHot = i;
			InvalidateRect(wnd, NULL, FALSE);
			TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, wnd, 0 };
			TrackMouseEvent(&tme);
			HWND tip = (HWND)GetWindowLongPtr(wnd, GWLP_USERDATA);
			if (tip)
				SendMessage(tip, TTM_POP, 0, 0);
		}
		return 0;
	}
	case WM_LBUTTONUP:
		if (GetCapture() == wnd)
			ReleaseCapture();
		return 0;
	case WM_MOUSELEAVE:
		if (g_texStripHot >= 0)
		{
			g_texStripHot = -1;
			InvalidateRect(wnd, NULL, FALSE);
		}
		return 0;
	}
	return DefWindowProc(wnd, msg, wParam, lParam);
}

/*
========================================================================

SEARCH BAR

under the browser, across the tab: a magnifier and the search field.
its top edge is where the browser visibly ends
========================================================================
*/

HWND g_hwndTexSearchBar;

static RECT TexSearch_Field(HWND wnd)
{
	RECT c;
	GetClientRect(wnd, &c);
	RECT f = { 6, 5, max(6 + 60, (int)c.right - 6), (int)c.bottom - 4 };
	return f;
}

static LRESULT CALLBACK TexSearch_Proc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_CREATE:
		g_texStripSearch = CreateWindowExA(0, "EDIT", "", WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
			0, 0, 10, 10, wnd, NULL, g_qeglobals.d_hInstance, NULL);
		SendMessage(g_texStripSearch, WM_SETFONT, (WPARAM)Theme::UIFont(), TRUE);
		Theme::DarkChild(g_texStripSearch, 0);	// bordered like every other field
		Theme::SearchBox(g_texStripSearch, L"Search...", TexNameSuggest);
		return 0;
	case WM_CTLCOLOREDIT:
		SetTextColor((HDC)wParam, Theme::Text);
		SetBkColor((HDC)wParam, Theme::Field);
		return (LRESULT)Theme::Brush(Theme::Field);
	case WM_COMMAND:
		if ((HWND)lParam == g_texStripSearch && HIWORD(wParam) == EN_CHANGE && !g_texStripSyncing && g_wndTexture && g_wndTexture->w_hwndSearch)
		{	// the browser's own (hidden) search box does the filtering
			char text[64] = "";
			GetWindowTextA(g_texStripSearch, text, sizeof(text));
			SetWindowTextA(g_wndTexture->w_hwndSearch, text);
		}
		return 0;
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(wnd, &ps);
		RECT c;
		GetClientRect(wnd, &c);
		Theme::Fill(dc, c, Theme::Panel);
		RECT edge = { 0, 0, c.right, 1 };
		Theme::Fill(dc, edge, Theme::Edge);
		EndPaint(wnd, &ps);
		return 0;
	}
	case WM_SIZE:
	{
		RECT f = TexSearch_Field(wnd);
		HDC dc = GetDC(wnd);
		HGDIOBJ old = SelectObject(dc, Theme::UIFont());
		TEXTMETRICA tm;
		GetTextMetricsA(dc, &tm);
		SelectObject(dc, old);
		ReleaseDC(wnd, dc);
		int h = tm.tmHeight + 8;	// as tall as the Entities filter
		MoveWindow(g_texStripSearch, f.left, (f.top + f.bottom - h) / 2 + 1, f.right - f.left, h, TRUE);
		InvalidateRect(wnd, NULL, FALSE);
		return 0;
	}
	}
	return DefWindowProc(wnd, msg, wParam, lParam);
}

/*
==================
TexSearchPanel

the search box under the browser, drawn by ImGui so it moves with the panes
without leaving old pixels behind. the browser's own (hidden) search box
still does the filtering: this shows its text and types into it
==================
*/
class TexSearchPanel : public ImGuiHost
{
public:
	TexSearchPanel() { name = "TexSearchPanel"; vbits = 0; minWidth = minHeight = 1; }
	void Initialize(HWND parent)
	{
		Create();
		SetWindowLong(wHwnd, GWL_EXSTYLE, 0);
		SetWindowLong(wHwnd, GWL_STYLE, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_TABSTOP);	// hidden until placed
		SetParent(wHwnd, parent);
		SetWindowPos(wHwnd, NULL, 0, 0, 100, TEXSEARCH_H, SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
	}

protected:
	char	buf[64] = "";
	std::string	pending;		// typed text, handed to the browser after the frame
	bool	hasPending = false;

	void Draw() override;
	int WindowProcedure(UINT uMsg, WPARAM wParam, LPARAM lParam) override
	{
		if (uMsg == WM_GETDLGCODE)
			return DLGC_WANTALLKEYS | DLGC_WANTCHARS | DLGC_WANTARROWS;
		if (uMsg == WM_APP + 8)
		{	// the browser refilters (and may draw) outside of our frame
			if (hasPending && g_wndTexture && g_wndTexture->w_hwndSearch)
				SetWindowTextA(g_wndTexture->w_hwndSearch, pending.c_str());
			hasPending = false;
			return 0;
		}
		return ImGuiHost::WindowProcedure(uMsg, wParam, lParam);
	}
};
static TexSearchPanel *s_texSearch;

void TexSearchPanel::Draw()
{
	const ImVec2 full = ImGui::GetIO().DisplaySize;
	ImGui::SetNextWindowPos(ImVec2(0, 0));
	ImGui::SetNextWindowSize(full);
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
	ImGui::Begin("##texsearch", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove
		| ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
	ImGui::PopStyleVar();
	ImDrawList *dl = ImGui::GetWindowDrawList();
	dl->AddRectFilled(ImVec2(0, 0), ImVec2(full.x, 1), IM_COL32(GetRValue(Theme::Edge), GetGValue(Theme::Edge), GetBValue(Theme::Edge), 255));

	ImGuiID id = ImGui::GetID("##search");
	if (ImGui::GetActiveID() != id && !hasPending && g_wndTexture && g_wndTexture->w_hwndSearch)
		GetWindowTextA(g_wndTexture->w_hwndSearch, buf, sizeof(buf));

	// the same field box as before: 6 in from the sides, as tall as the Entities filter
	float left = 6, right = max(left + 60, full.x - 6), top = 5, bottom = full.y - 4;
	float h = min(bottom - top, ImGui::GetFontSize() + 8);
	float y = floorf((top + bottom - h) * 0.5f) + 1;
	ImGui::SetCursorPos(ImVec2(left, y));
	ImGui::SetNextItemWidth(right - left);
	ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(24, max(0.0f, floorf((h - ImGui::GetFontSize()) * 0.5f))));
	if (ImGui::InputTextWithHint("##search", "Search...", buf, sizeof(buf), ImGuiInputTextFlags_EscapeClearsAll))
	{
		pending = buf;
		hasPending = true;
		PostMessage(wHwnd, WM_APP + 8, 0, 0);
	}
	ImGui::PopStyleVar();

	// the magnifier in the left margin
	const ImU32 ink = IM_COL32(150, 152, 155, 255);
	ImVec2 o(left + 4, y + floorf((h - 16) * 0.5f));
	dl->AddCircle(ImVec2(o.x + 6.5f, o.y + 6.5f), 4.4f, ink, 0, 1.6f);
	dl->AddLine(ImVec2(o.x + 9.8f, o.y + 9.8f), ImVec2(o.x + 13.4f, o.y + 13.4f), ink, 2.4f);
	ImGui::End();
}

void WndTexStrip_Create()
{
	if (g_hwndTexStrip)
		return;
	WNDCLASSA sc = {};
	sc.lpfnWndProc = TexSearch_Proc;
	sc.hInstance = g_qeglobals.d_hInstance;
	sc.hCursor = LoadCursor(NULL, IDC_IBEAM);
	sc.lpszClassName = "EqdTexSearch";
	RegisterClassA(&sc);
	s_texSearch = new TexSearchPanel();
	s_texSearch->Initialize(g_hwndMain);
	if (s_texSearch->wHwnd)
		g_hwndTexSearchBar = s_texSearch->wHwnd;
	else
	{	// no GL for it: the Win32 search bar
		delete s_texSearch;
		s_texSearch = nullptr;
		g_hwndTexSearchBar = CreateWindowExA(0, "EqdTexSearch", "", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
			0, 0, 100, TEXSEARCH_H, g_hwndMain, NULL, g_qeglobals.d_hInstance, NULL);
	}
	WNDCLASSA wc = {};
	wc.lpfnWndProc = TexStrip_Proc;
	wc.hInstance = g_qeglobals.d_hInstance;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.lpszClassName = "EqdTexStrip";
	RegisterClassA(&wc);
	g_hwndTexStrip = CreateWindowExA(0, "EqdTexStrip", "", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
		0, 0, 100, TEXSTRIP_H, g_hwndMain, NULL, g_qeglobals.d_hInstance, NULL);
	// start with whatever the browser was already searching for
	if (!s_texSearch && g_wndTexture && g_wndTexture->w_hwndSearch)
	{
		char text[64] = "";
		GetWindowTextA(g_wndTexture->w_hwndSearch, text, sizeof(text));
		g_texStripSyncing = true;
		SetWindowTextA(g_texStripSearch, text);
		g_texStripSyncing = false;
	}
}

void WndTexStrip_Refresh()
{
	if (g_hwndTexStrip)
		InvalidateRect(g_hwndTexStrip, NULL, FALSE);
}
