//==============================
//	WndMain.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Theme.h"
#include "WndMain.h"
#include "WndCamera.h"
#include "WndGrid.h"
#include "WndZChecker.h"
#include "WndTexture.h"
#include "WndEntity.h"
#include "WndConsole.h"
#include "WndSurf.h"
#include "TextureTool.h"
#include "select.h"

#include "TextureView.h"
#include "Tool.h"
#include "Command.h"
#include "map.h"
#include "WndFiles.h"
#include "ManipTool.h"
#include "WndLevel.h"
#include "WndTexList.h"

HWND	g_hwndMain;
HWND	g_hwndSplash;


WndCamera	*g_wndCamera;
WndGrid		*g_wndGrid[4];
WndZChecker	*g_wndZ;
WndTexture	*g_wndTexture;
WndEntity	*g_wndEntity;
WndConsole	*g_wndConsole;

int		g_nUpdateBits = 0;
int		g_nScreenWidth;
int		g_nScreenHeight;
int		g_nInspectorMode;		// W_TEXTURE, W_ENTITY, or W_CONSOLE


/*
============
SplashDlgProc
============
*/
INT_PTR CALLBACK SplashDlgProc(
	HWND	hwndDlg,// handle to dialog box
	UINT	uMsg,	// message
	WPARAM	wParam,	// first message parameter
	LPARAM	lParam 	// second message parameter
)
{
	switch (uMsg)
	{
	case WM_INITDIALOG:
		ShowWindow(hwndDlg, SW_SHOW);
		InvalidateRect(hwndDlg, NULL, FALSE);
		UpdateWindow(hwndDlg);
		SetTimer(hwndDlg, QE_TIMERSPLASH, 3000, nullptr);
		return FALSE;

	case WM_TIMER:
//	case WM_LBUTTONDOWN:
		DestroyWindow(hwndDlg);
		return FALSE;
	case WM_CLOSE:
		KillTimer(hwndDlg, QE_TIMERSPLASH);
		return FALSE;
	}
	return 0;
}

void WndSplash_Create()
{
#ifndef _DEBUG
	g_hwndSplash = CreateDialog(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_SPLASH), g_hwndMain, SplashDlgProc);
#endif
}
void WndSplash_Destroy() 
{
#ifndef _DEBUG
	DestroyWindow(g_hwndSplash);
#endif
}

/*
==============================================================================

	CHILD WINDOWS

==============================================================================
*/

int		WndMain_Layout();

/*
==================
WndMain_SetInspectorMode

console is docked; textures and entities are floating windows
which only the user (or the entity color picker) opens
==================
*/
void WndMain_SetInspectorMode(int nType)
{
	if (nType == W_ENTITY && WndMain_Layout() == LAYOUT_C)
		WndMain_ShowSideTab(SIDE_ENTITIES, true);
	else if (nType == W_ENTITY)
	{
		g_wndEntity->Show();
		g_wndEntity->Focus();
	}
	else if (nType == W_CONSOLE)
		g_wndConsole->ScrollToEnd();

	g_nInspectorMode = nType;
}

/*
==============================================================================

	DOCKED LAYOUT

	+----------------+---------------------+
	|                |      XY grid        |
	|     camera     |                     |
	|                +----------+----------+
	+----------------+   side   |  front   |
	|    console     |          |          |
	+----------------+----------+----------+

==============================================================================
*/

#define DOCK_GAP 8

enum { DIV_NONE, DIV_MAIN, DIV_CONSOLE, DIV_TOPGRID, DIV_LOWGRIDS, DIV_LAYERS, DIV_TEXLIST };

// divider positions as fractions of the docking area
static struct dockSplit_t {
	float main, console, topgrid, lowgrids;
} g_dock = { 0.565f, 0.87f, 0.54f, 0.5f };

// viewport A keeps its own splits; lowgrids is unused there
static const dockSplit_t g_defaultDockA = { 0.5f, 0.87f, 0.5f, 0.5f };
static dockSplit_t g_dockA = g_defaultDockA;
static int	g_nLayout = LAYOUT_C;	// big 3D view and side panel unless one was saved

// viewport C: one big view and a tabbed panel. only main and console are used
static const dockSplit_t g_defaultDockC = { 0.72f, 0.87f, 0.54f, 0.5f };
static dockSplit_t g_dockC = g_defaultDockC;
static int	g_nSideTab = SIDE_SURFACES;
static int	g_nSurfHeight;		// 0: just tall enough for the controls
static bool	g_bTexFolded;		// Textures folded away under its heading
static bool	g_bSideDocked;
#define SIDE_TABHEIGHT 22
#define SIDE_HEADER (DOCK_GAP + 24)	// splitter and "Textures" heading, drag to resize

static dockSplit_t &Dock() { return g_nLayout == LAYOUT_A ? g_dockA : g_nLayout == LAYOUT_C ? g_dockC : g_dock; }

// which view sits in each pane of each layout. panes are numbered camera spot
// first, then the other three in reading order
enum { VIEW_PERSPECTIVE, VIEW_TOP, VIEW_FRONT, VIEW_LEFT, NUM_VIEWS };
static const int g_defaultPanes[NUM_LAYOUTS][NUM_VIEWS] = {
	{ VIEW_PERSPECTIVE, VIEW_TOP, VIEW_FRONT, VIEW_LEFT },	// A
	{ VIEW_PERSPECTIVE, VIEW_TOP, VIEW_LEFT, VIEW_FRONT },	// B
	{ VIEW_PERSPECTIVE, VIEW_TOP, VIEW_FRONT, VIEW_LEFT }	// C only shows the first
};
static int g_panes[NUM_LAYOUTS][NUM_VIEWS] = {
	{ VIEW_PERSPECTIVE, VIEW_TOP, VIEW_FRONT, VIEW_LEFT },
	{ VIEW_PERSPECTIVE, VIEW_TOP, VIEW_LEFT, VIEW_FRONT },
	{ VIEW_PERSPECTIVE, VIEW_TOP, VIEW_FRONT, VIEW_LEFT }
};

static Window *WndMain_ViewWindow(int view)
{
	switch (view)
	{
	case VIEW_TOP:		return g_wndGrid[0];
	case VIEW_FRONT:	return g_wndGrid[2];
	case VIEW_LEFT:		return g_wndGrid[1];
	}
	return g_wndCamera;
}

static Window *WndMain_PaneWindow(int pane) { return WndMain_ViewWindow(g_panes[g_nLayout][pane]); }

static int WndMain_PaneShowing(int view)
{
	for (int i = 0; i < NUM_VIEWS; i++)
		if (g_panes[g_nLayout][i] == view)
			return i;
	return 0;
}

static bool	g_bDockReady = false;
static bool	g_bDockConsole = true;	// console panel shown
static int	g_nDragDivider = DIV_NONE;

static RECT WndMain_DockArea()
{
	RECT area, status, toolbar;
	GetWindowRect(g_hwndRebar, &toolbar);
	GetWindowRect(g_hwndStatus, &status);
	GetClientRect(g_hwndMain, &area);
	area.top = toolbar.bottom - toolbar.top;
	area.bottom -= status.bottom - status.top;
	return area;
}

static int DockLerp(int lo, int hi, float f) { return lo + (int)((hi - lo) * f); }

// move a panel only if its rectangle actually changes, and repaint just that one,
// so panels not touched by a divider drag (the console especially) stay still
static void WndMain_DockPanel(Window *w, int l, int t, int r, int b)
{
	RECT now;
	GetWindowRect(w->wHwnd, &now);
	MapWindowPoints(NULL, GetParent(w->wHwnd), (POINT*)&now, 2);	// the main window, or the floating Textures frame
	if (IsWindowVisible(w->wHwnd) && now.left == l && now.top == t && now.right == r && now.bottom == b)
		return;

	w->SetPosition(l, t, r, b, true);
	RedrawWindow(w->wHwnd, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN | RDW_UPDATENOW);
}

static float g_fLayersSplit = 0.16f;	// layers list height, as a fraction of the side panel
static bool	g_bLayersFolded;			// folded up to just the "Layers" heading
static int	g_nTexListW;				// Textures tab: wad list width as dragged, 0 for the default
#define LAYERS_FOLDED_H 24				// the heading, as WndLevel draws it

// the whole side panel: layers on top, then the tabs
static RECT WndMain_SideFull()
{
	RECT a = WndMain_DockArea();
	a.left = DockLerp(a.left, a.right, g_dockC.main) + DOCK_GAP - DOCK_GAP / 2;
	return a;
}

// bottom edge of the layers list; the splitter strip sits under it
static int WndMain_LayersBottom()
{
	RECT a = WndMain_SideFull();
	if (g_bLayersFolded)
		return a.top + LAYERS_FOLDED_H;
	int h = a.bottom - a.top;
	int most = max(90, h - 240);	// leave the tabs some room
	return a.top + max(90, min(most, (int)(h * g_fLayersSplit)));
}

// the tabbed part, under the layers
static RECT WndMain_SideArea()
{
	RECT a = WndMain_SideFull();
	a.top = WndMain_LayersBottom() + DOCK_GAP;
	return a;
}

static RECT WndMain_SideTabRect(int tab)
{
	RECT a = WndMain_SideArea();
	int w = a.right - a.left;
	RECT r = { a.left + w * tab / NUM_SIDETABS, a.top, a.left + w * (tab + 1) / NUM_SIDETABS, a.top + SIDE_TABHEIGHT };
	return r;
}

static int WndMain_SurfSplit();

// the panels clip themselves out, so filling the dock area only colors the gaps
static void WndMain_PaintDividers(HDC dc)
{
	if (!g_bDockReady)
		return;

	RECT a = WndMain_DockArea(), client;
	GetClientRect(g_hwndMain, &client);
	int saved = SaveDC(dc);
	ExcludeClipRect(dc, a.left, a.top, a.right, a.bottom);
	Theme::Fill(dc, client, Theme::Panel);
	RestoreDC(dc, saved);
	Theme::Fill(dc, a, Theme::Edge);

	const dockSplit_t &d = Dock();
	int x = DockLerp(a.left, a.right, d.main);
	int midY = (a.top + a.bottom) / 2;

	if (g_nLayout == LAYOUT_A)
	{
		int bot = g_bDockConsole ? DockLerp(a.top, a.bottom, d.console) : a.bottom;
		int mid = DockLerp(a.top, bot, d.topgrid);
		if (g_bDockConsole)
			Theme::Grip(dc, (a.left + a.right) / 2, bot, false);
		Theme::Grip(dc, x, (a.top + mid) / 2, true);
		Theme::Grip(dc, (a.left + x) / 2, mid, false);
		return;
	}

	Theme::Grip(dc, x, midY, true);
	if (g_bDockConsole)
		Theme::Grip(dc, (a.left + x) / 2, DockLerp(a.top, a.bottom, d.console), false);
	if (g_nLayout == LAYOUT_B)
	{
		int mid = DockLerp(a.top, a.bottom, d.topgrid);
		Theme::Grip(dc, (x + a.right) / 2, mid, false);
		Theme::Grip(dc, DockLerp(x, a.right, d.lowgrids), (mid + a.bottom) / 2, true);
	}
}

static void WndMain_PaintSideTabs(HDC dc)
{
	if (g_nLayout != LAYOUT_C || !g_bDockReady)
		return;

	static const char *names[NUM_SIDETABS] = { "Entities", "Surfaces", "Textures" };
	// splitter between the layers and the tabs
	{
		RECT full = WndMain_SideFull();
		int lb = WndMain_LayersBottom();
		RECT strip = { full.left, lb, full.right, lb + DOCK_GAP };
		Theme::Fill(dc, strip, Theme::Edge);
		Theme::Grip(dc, (full.left + full.right) / 2, lb + DOCK_GAP / 2, false);
	}

	HGDIOBJ oldFont = SelectObject(dc, Theme::UIFont());
	SetBkMode(dc, TRANSPARENT);
	for (int i = 0; i < NUM_SIDETABS; i++)
	{
		RECT r = WndMain_SideTabRect(i);
		bool active = i == g_nSideTab;
		Theme::Fill(dc, r, active ? Theme::Panel : Theme::Button);
		if (active)
		{
			RECT line = { r.left, r.top, r.right, r.top + 2 };
			Theme::Fill(dc, line, Theme::Accent);
		}
		else
			Theme::Frame(dc, r, Theme::Edge);
		SetTextColor(dc, active ? Theme::Text : RGB(160, 162, 164));
		DrawText(dc, names[i], -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
	}
	if (g_nSideTab == SIDE_TEXTURES && !g_texListHidden)
	{
		// draggable gap between the wad list and the previews
		RECT a = WndMain_SideArea();
		int gap = a.left + WndTexList_Width(a.right - a.left, g_nTexListW);
		RECT strip = { gap, a.top + SIDE_TABHEIGHT + TEXSTRIP_H, gap + DOCK_GAP, a.bottom - TEXSEARCH_H };
		Theme::Fill(dc, strip, Theme::Edge);
		Theme::Grip(dc, gap + DOCK_GAP / 2, (strip.top + strip.bottom) / 2, true);
	}
	SelectObject(dc, oldFont);
}

static void WndMain_TexFloatAdopt();
static void WndMain_TexFloatRelease();

// put the inspectors into the side panel, or give them their own windows back
static void WndMain_ParkInspectors(bool park)
{
	if (park == g_bSideDocked)
		return;
	g_bSideDocked = park;
	if (park)
	{
		g_wndEntity->Park();
		WndMain_TexFloatRelease();	// from the floating Textures frame, if it was there
		g_wndTexture->Park();
		WndSurf_Dock();
		WndLevel_Create();
		WndTexList_Create();
		WndTexStrip_Create();
		g_wndTexture->ShowBar(false);
	}
	else
	{
		g_wndEntity->Unpark();
		WndSurf_Undock();
		if (g_hwndLevel)
			ShowWindow(g_hwndLevel, SW_HIDE);
		WndMain_TexFloatAdopt();	// Textures gets its floating frame, laid out like the tab
	}
}

// the Surfaces tab is all face controls and UV view now; textures have their own tab
static int WndMain_SurfSplit()
{
	return WndMain_SideArea().bottom;
}


static bool WndMain_OverTexFold(POINT p)
{
	return false;	// the fold went away with the Textures tab
}

// the Textures panel's insides: control strip on top, search bar at the bottom, the wad list
// on the left and the browser beside it. a is in the client coordinates of whatever holds
// them: the main window's Textures tab, or the floating Textures frame
static void WndMain_LayoutTexPanel(RECT a)
{
	if (g_hwndTexStrip)	// the controls, across the whole tab
		SetWindowPos(g_hwndTexStrip, HWND_TOP, a.left, a.top, a.right - a.left, TEXSTRIP_H, SWP_NOACTIVATE | SWP_SHOWWINDOW);
	a.top += TEXSTRIP_H;
	if (g_hwndTexSearchBar)	// search under it all
	{
		a.bottom -= TEXSEARCH_H;
		SetWindowPos(g_hwndTexSearchBar, HWND_TOP, a.left, a.bottom, a.right - a.left, TEXSEARCH_H, SWP_NOACTIVATE | SWP_SHOWWINDOW);
	}
	int listW = WndTexList_Width(a.right - a.left, g_nTexListW);
	if (g_texListHidden)
	{	// no wad list, no gap: the browser takes the whole width
		if (g_hwndTexList)
			ShowWindow(g_hwndTexList, SW_HIDE);
		listW = -DOCK_GAP;
	}
	else if (g_hwndTexList)
	{
		SetWindowPos(g_hwndTexList, HWND_TOP, a.left, a.top, listW, a.bottom - a.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
		WndTexList_Refresh();
	}
	{	// docked, the browser gets the thin frame the Entities boxes have
		LONG style = GetWindowLong(g_wndTexture->wHwnd, GWL_STYLE);
		if (!(style & WS_BORDER))
		{
			SetWindowLong(g_wndTexture->wHwnd, GWL_STYLE, style | WS_BORDER);
			SetWindowPos(g_wndTexture->wHwnd, 0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
			RECT c;	// its client shrank: lay out again
			GetClientRect(g_wndTexture->wHwnd, &c);
			SendMessage(g_wndTexture->wHwnd, WM_SIZE, SIZE_RESTORED, MAKELPARAM(c.right, c.bottom));
		}
	}
	WndMain_DockPanel(g_wndTexture, a.left + listW + DOCK_GAP, a.top, a.right, a.bottom);
}

/*
==================
floating Textures frame

in the 4-view layouts the Textures panel is its own window, laid out exactly like the
docked Textures tab (same strip, wad list, browser and search bar, by the same code)
==================
*/
static HWND	g_hwndTexFloat;
static bool	g_bTexFloatDrag;		// dragging the gap between the wad list and the browser
#define TEXFLOAT_PAD 4
struct texFloatPos_t { RECT rc; BOOL vis; };

static RECT WndMain_TexFloatArea()
{
	RECT a;
	GetClientRect(g_hwndTexFloat, &a);
	InflateRect(&a, -TEXFLOAT_PAD, -TEXFLOAT_PAD);
	return a;
}

// x of the gap between the wad list and the browser
static int WndMain_TexFloatGap(const RECT &a)
{
	return a.left + WndTexList_Width(a.right - a.left, g_nTexListW);
}

static void WndMain_TexFloatLayout()
{
	if (!g_hwndTexFloat || !g_wndTexture->parked || GetParent(g_wndTexture->wHwnd) != g_hwndTexFloat)
		return;
	WndMain_LayoutTexPanel(WndMain_TexFloatArea());
	InvalidateRect(g_hwndTexFloat, NULL, TRUE);
}

static LRESULT CALLBACK WndMain_TexFloatProc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_SIZE:
		WndMain_TexFloatLayout();
		return 0;
	case WM_GETMINMAXINFO:
		((MINMAXINFO*)lParam)->ptMinTrackSize.x = 320;
		((MINMAXINFO*)lParam)->ptMinTrackSize.y = 240;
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
		RECT a = WndMain_TexFloatArea();
		int gap = WndMain_TexFloatGap(a);
		RECT strip = { gap, a.top + TEXSTRIP_H, gap + DOCK_GAP, a.bottom - TEXSEARCH_H };
		if (!g_texListHidden)
		{
			Theme::Fill(dc, strip, Theme::Edge);	// the same draggable gap as the docked tab
			Theme::Grip(dc, gap + DOCK_GAP / 2, (strip.top + strip.bottom) / 2, true);
		}
		EndPaint(wnd, &ps);
		return 0;
	}
	case WM_SETCURSOR:
	{
		POINT p;
		GetCursorPos(&p);
		ScreenToClient(wnd, &p);
		RECT a = WndMain_TexFloatArea();
		int gap = WndMain_TexFloatGap(a);
		if (LOWORD(lParam) == HTCLIENT && !g_texListHidden && (g_bTexFloatDrag || (p.x >= gap - 1 && p.x <= gap + DOCK_GAP && p.y > a.top + TEXSTRIP_H && p.y < a.bottom - TEXSEARCH_H)))
		{
			SetCursor(LoadCursor(NULL, IDC_SIZEWE));
			return TRUE;
		}
		break;
	}
	case WM_LBUTTONDOWN:
	{
		RECT a = WndMain_TexFloatArea();
		int gap = WndMain_TexFloatGap(a);
		int x = (short)LOWORD(lParam), y = (short)HIWORD(lParam);
		if (!g_texListHidden && x >= gap - 1 && x <= gap + DOCK_GAP && y > a.top + TEXSTRIP_H && y < a.bottom - TEXSEARCH_H)
		{
			g_bTexFloatDrag = true;
			SetCapture(wnd);
		}
		return 0;
	}
	case WM_MOUSEMOVE:
		if (g_bTexFloatDrag)
		{
			RECT a = WndMain_TexFloatArea();
			int x = (short)LOWORD(lParam);
			g_nTexListW = WndTexList_Width(a.right - a.left, max(1, (int)(x - a.left - DOCK_GAP / 2)));
			WndMain_TexFloatLayout();
			UpdateWindow(wnd);
		}
		return 0;
	case WM_LBUTTONUP:
	case WM_CAPTURECHANGED:
		if (g_bTexFloatDrag)
		{
			g_bTexFloatDrag = false;
			if (msg == WM_LBUTTONUP)
				ReleaseCapture();
		}
		return 0;
	case WM_SETFOCUS:
		if (g_wndTexture && GetParent(g_wndTexture->wHwnd) == wnd)
			SetFocus(g_wndTexture->wHwnd);
		return 0;
	case WM_CLOSE:
		ShowWindow(wnd, SW_HIDE);	// kept, like the other floating panels
		return 0;
	}
	return DefWindowProc(wnd, msg, wParam, lParam);
}

static void WndMain_TexFloatCreate()
{
	if (g_hwndTexFloat)
		return;
	WNDCLASSA wc = {};
	wc.lpfnWndProc = WndMain_TexFloatProc;
	wc.hInstance = g_qeglobals.d_hInstance;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.hIcon = LoadIcon(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDI_ICON1));
	wc.lpszClassName = "eqdTexFloat";
	RegisterClassA(&wc);

	// where it was last time, else where the old floating browser was
	texFloatPos_t pos;
	long size = sizeof(pos);
	if (!Sys_RegistryLoadInfo("TexFloatPos", &pos, &size) || !MonitorFromRect(&pos.rc, MONITOR_DEFAULTTONULL))
	{
		GetWindowRect(g_wndTexture->wHwnd, &pos.rc);
		if (pos.rc.right - pos.rc.left < 400)
			pos.rc.right = pos.rc.left + 560;
		if (pos.rc.bottom - pos.rc.top < 300)
			pos.rc.bottom = pos.rc.top + 640;
	}
	g_hwndTexFloat = CreateWindowExA(0, "eqdTexFloat", "Textures", QE3_FLOAT_STYLE,
		pos.rc.left, pos.rc.top, pos.rc.right - pos.rc.left, pos.rc.bottom - pos.rc.top,
		g_hwndMain, NULL, g_qeglobals.d_hInstance, NULL);
	Window::DarkTitleBar(g_hwndTexFloat);
}

// put the Textures panel into its floating frame (4-view layouts). safe to call again
static void WndMain_TexFloatAdopt()
{
	if (!g_wndTexture || !g_wndTexture->wHwnd)
		return;
	if (g_hwndTexFloat && g_wndTexture->parked && GetParent(g_wndTexture->wHwnd) == g_hwndTexFloat)
		return;
	bool wasFloating = !g_wndTexture->parked;	// first time: the old top-level browser
	bool show = wasFloating && IsWindowVisible(g_wndTexture->wHwnd);
	WndMain_TexFloatCreate();
	if (!g_hwndTexFloat)
		return;
	texFloatPos_t pos;
	long size = sizeof(pos);
	if (Sys_RegistryLoadInfo("TexFloatPos", &pos, &size))
		show = pos.vis != 0;

	WndTexList_Create();
	WndTexStrip_Create();
	g_wndTexture->Park(g_hwndTexFloat);
	g_wndTexture->ShowBar(false);	// the strip and search bar have the controls
	HWND parts[3] = { g_hwndTexList, g_hwndTexStrip, g_hwndTexSearchBar };
	for (HWND h : parts)
		if (h && GetParent(h) != g_hwndTexFloat)
			SetParent(h, g_hwndTexFloat);
	WndMain_TexFloatLayout();
	if (show && !IsWindowVisible(g_hwndTexFloat))
		ShowWindow(g_hwndTexFloat, SW_SHOWNA);
}

// back into the main window for the Textures tab
static void WndMain_TexFloatRelease()
{
	if (!g_hwndTexFloat)
		return;
	WndMain_TexFloatSave();
	ShowWindow(g_hwndTexFloat, SW_HIDE);
	HWND parts[3] = { g_hwndTexList, g_hwndTexStrip, g_hwndTexSearchBar };
	for (HWND h : parts)
		if (h && GetParent(h) != g_hwndMain)
		{
			ShowWindow(h, SW_HIDE);
			SetParent(h, g_hwndMain);
		}
	if (g_wndTexture->parked && GetParent(g_wndTexture->wHwnd) != g_hwndMain)
		g_wndTexture->Park(g_hwndMain);
}

void WndMain_TexFloatSave()
{
	if (!g_hwndTexFloat)
		return;
	texFloatPos_t pos;
	WINDOWPLACEMENT wp = { sizeof(wp) };
	GetWindowPlacement(g_hwndTexFloat, &wp);
	pos.rc = wp.rcNormalPosition;
	pos.vis = IsWindowVisible(g_hwndTexFloat);
	Sys_RegistrySaveInfo("TexFloatPos", &pos, sizeof(pos));
}

// T, the Panels button and Window > Texture View in the 4-view layouts
void WndMain_ToggleTexFloat()
{
	WndMain_TexFloatAdopt();
	if (!g_hwndTexFloat)
		return;
	if (IsWindowVisible(g_hwndTexFloat) && !IsIconic(g_hwndTexFloat))
		ShowWindow(g_hwndTexFloat, SW_HIDE);
	else
	{
		ShowWindow(g_hwndTexFloat, SW_SHOWNORMAL);
		WndMain_TexFloatLayout();
		SetForegroundWindow(g_hwndTexFloat);
		g_wndTexture->texv->Refresh();	// it may have missed updates while hidden
	}
}

static void WndMain_PlaceSidePanel()
{
	RECT a = WndMain_SideArea();
	a.top += SIDE_TABHEIGHT;
	bool surfaces = g_nSideTab == SIDE_SURFACES;
	bool textures = g_nSideTab == SIDE_TEXTURES;

	// the layers list always sits on top of the tabs
	if (g_hwndLevel)
	{
		RECT full = WndMain_SideFull();
		int lb = WndMain_LayersBottom();
		RECT now;
		GetWindowRect(g_hwndLevel, &now);
		MapWindowPoints(NULL, g_hwndMain, (POINT*)&now, 2);
		if (!IsWindowVisible(g_hwndLevel) || now.left != full.left || now.top != full.top || now.right != full.right || now.bottom != lb)
		{
			SetWindowPos(g_hwndLevel, HWND_TOP, full.left, full.top, full.right - full.left, lb - full.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
			WndLevel_Refresh();
		}
	}

	// don't leave the keyboard on a hidden page
	HWND focus = GetFocus();
	HWND hidden[3] = {
		g_nSideTab != SIDE_ENTITIES ? g_wndEntity->wHwnd : NULL,
		!surfaces ? g_hwndSurfaceDlg : NULL,
		!textures ? g_wndTexture->wHwnd : NULL };
	for (int i = 0; i < 3; i++)
		if (focus && hidden[i] && (focus == hidden[i] || IsChild(hidden[i], focus)))
			SetFocus(g_hwndMain);

	if (textures)
	{
		// wad list on the left, the browser on the right
		g_wndEntity->Hide();
		if (g_hwndSurfaceDlg)
			ShowWindow(g_hwndSurfaceDlg, SW_HIDE);
		WndMain_LayoutTexPanel(a);
		return;
	}
	if (g_hwndTexList)
		ShowWindow(g_hwndTexList, SW_HIDE);
	if (g_hwndTexStrip)
		ShowWindow(g_hwndTexStrip, SW_HIDE);
	if (g_hwndTexSearchBar)
		ShowWindow(g_hwndTexSearchBar, SW_HIDE);

	if (surfaces)
	{
		g_wndEntity->Hide();
		int split = WndMain_SurfSplit();
		if (g_hwndSurfaceDlg)
		{
			// only touch the dialog when it changes, or it flickers during drags
			RECT now;
			GetWindowRect(g_hwndSurfaceDlg, &now);
			MapWindowPoints(NULL, g_hwndMain, (POINT*)&now, 2);
			bool shown = IsWindowVisible(g_hwndSurfaceDlg) != 0;
			if (shown && now.left == a.left && now.top == a.top && now.right == a.right)
			{
				// only the height moved: keep what's drawn, paint just what appears
				if (now.bottom != split)
				{
					SetWindowPos(g_hwndSurfaceDlg, NULL, 0, 0, a.right - a.left, split - a.top, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
					UpdateWindow(g_hwndSurfaceDlg);
				}
			}
			else
			{
				SetWindowPos(g_hwndSurfaceDlg, HWND_TOP, a.left, a.top, a.right - a.left, split - a.top,
					SWP_NOACTIVATE | SWP_SHOWWINDOW | SWP_NOCOPYBITS);
				if (!shown)
					WndSurf_UpdateUI();
				RedrawWindow(g_hwndSurfaceDlg, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
			}
		}
		g_wndTexture->Hide();
	}
	else
	{
		g_wndTexture->Hide();
		if (g_hwndSurfaceDlg)
			ShowWindow(g_hwndSurfaceDlg, SW_HIDE);
		WndMain_DockPanel(g_wndEntity, a.left, a.top, a.right, a.bottom);
	}
}

static void WndMain_ApplyDock()
{
	if (!g_bDockReady || IsIconic(g_hwndMain))
		return;

	RECT a = WndMain_DockArea();

	WndMain_ParkInspectors(g_nLayout == LAYOUT_C);
	if (g_nLayout != LAYOUT_C)
		WndMain_TexFloatAdopt();	// at startup ParkInspectors(false) does nothing

	if (g_nLayout == LAYOUT_C)
	{
		int x = DockLerp(a.left, a.right, g_dockC.main);
		int con = DockLerp(a.top, a.bottom, g_dockC.console);
		int g = DOCK_GAP / 2, g2 = DOCK_GAP - g;

		g_wndZ->SetPosition(a.left, a.top, a.left + 64, a.bottom, false);
		for (int i = 1; i < NUM_VIEWS; i++)
			WndMain_PaneWindow(i)->Hide();
		if (g_bDockConsole)
		{
			WndMain_DockPanel(WndMain_PaneWindow(0), a.left, a.top, x - g, con - g);
			WndMain_DockPanel(g_wndConsole, a.left, con + g2, x - g, a.bottom);
		}
		else
		{
			g_wndConsole->Hide();
			WndMain_DockPanel(WndMain_PaneWindow(0), a.left, a.top, x - g, a.bottom);
		}
		WndMain_PlaceSidePanel();

		InvalidateRect(g_hwndMain, NULL, TRUE);
		UpdateWindow(g_hwndMain);
		return;
	}

	if (g_nLayout == LAYOUT_A)
	{
		// four equal views, console strip across the bottom
		int x = DockLerp(a.left, a.right, g_dockA.main);
		int bot = g_bDockConsole ? DockLerp(a.top, a.bottom, g_dockA.console) : a.bottom;
		int mid = DockLerp(a.top, bot, g_dockA.topgrid);
		int g = DOCK_GAP / 2, g2 = DOCK_GAP - g;
		int end = g_bDockConsole ? bot - g : bot;

		g_wndZ->SetPosition(a.left, a.top, a.left + 64, a.bottom, false);
		if (g_bDockConsole)
			WndMain_DockPanel(g_wndConsole, a.left, bot + g2, a.right, a.bottom);
		else
			g_wndConsole->Hide();
		WndMain_DockPanel(WndMain_PaneWindow(0), a.left, a.top, x - g, mid - g);
		WndMain_DockPanel(WndMain_PaneWindow(1), x + g2, a.top, a.right, mid - g);
		WndMain_DockPanel(WndMain_PaneWindow(2), a.left, mid + g2, x - g, end);
		WndMain_DockPanel(WndMain_PaneWindow(3), x + g2, mid + g2, a.right, end);

		InvalidateRect(g_hwndMain, NULL, TRUE);
		UpdateWindow(g_hwndMain);
		return;
	}

	int x = DockLerp(a.left, a.right, g_dock.main);
	int con = DockLerp(a.top, a.bottom, g_dock.console);
	int mid = DockLerp(a.top, a.bottom, g_dock.topgrid);
	int low = DockLerp(x, a.right, g_dock.lowgrids);
	int g = DOCK_GAP / 2, g2 = DOCK_GAP - g;

	g_wndZ->SetPosition(a.left, a.top, a.left + 64, a.bottom, false);
	if (g_bDockConsole)
	{
		WndMain_DockPanel(WndMain_PaneWindow(0), a.left, a.top, x - g, con - g);
		WndMain_DockPanel(g_wndConsole, a.left, con + g2, x - g, a.bottom);
	}
	else
	{
		// the big pane takes over the console's space
		g_wndConsole->Hide();
		WndMain_DockPanel(WndMain_PaneWindow(0), a.left, a.top, x - g, a.bottom);
	}
	WndMain_DockPanel(WndMain_PaneWindow(1), x + g2, a.top, a.right, mid - g);
	WndMain_DockPanel(WndMain_PaneWindow(2), x + g2, mid + g2, low - g, a.bottom);
	WndMain_DockPanel(WndMain_PaneWindow(3), low + g2, mid + g2, a.right, a.bottom);

	// clear the gaps; the main window clips its children, so panels aren't erased
	InvalidateRect(g_hwndMain, NULL, TRUE);
	UpdateWindow(g_hwndMain);
}

// exchange the views in two panes, so every view stays on screen
static void WndMain_SwapPanes(int i, int j)
{
	int *panes = g_panes[g_nLayout];
	int view = panes[i];
	panes[i] = panes[j];
	panes[j] = view;
	WndMain_ApplyDock();
	WndMain_UpdateWindows(W_XY | W_CAMERA);
}

/*
==================
WndMain_CyclePane

the pane under the mouse moves on to the next view: perspective, top, front,
left. with the mouse elsewhere (toolbar, menu) it's the upper right pane
==================
*/
void WndMain_CyclePane()
{
	POINT p;
	GetCursorPos(&p);
	HWND under = WndMain_WindowForPoint(p);

	int pane = g_nLayout == LAYOUT_C ? 0 : 1;
	for (int i = 0; i < NUM_VIEWS; i++)
		if (WndMain_PaneWindow(i)->wHwnd == under)
			pane = i;

	int next = (g_panes[g_nLayout][pane] + 1) % NUM_VIEWS;
	WndMain_SwapPanes(pane, WndMain_PaneShowing(next));
}

/*
==================
WndMain_ShowView

viewport C has one pane: put the given view in it
==================
*/
void WndMain_ShowView(int view)
{
	WndMain_SwapPanes(0, WndMain_PaneShowing(view));
}

/*
==================
WndMain_ShowSideTab

viewport C only
==================
*/
void WndMain_ShowSideTab(int tab, bool focus)
{
	if (g_nLayout != LAYOUT_C || !g_bSideDocked)
		return;

	if (tab != g_nSideTab)
	{
		g_nSideTab = tab;
		WndMain_PlaceSidePanel();
		RECT a = WndMain_SideArea();
		InvalidateRect(g_hwndMain, &a, TRUE);
	}
	if (focus)
	{
		if (tab == SIDE_ENTITIES)
			g_wndEntity->Focus();
		else if (tab == SIDE_SURFACES && g_hwndSurfaceDlg)
			SetFocus(g_hwndSurfaceDlg);
	}
}

/*
==================
WndMain_FoldLayers

the layers list folds up to its heading, giving the tabs the space
==================
*/
bool WndMain_LayersFolded() { return g_bLayersFolded && g_nLayout == LAYOUT_C; }

void WndMain_FoldLayers(bool fold)
{
	if (g_nLayout != LAYOUT_C || fold == g_bLayersFolded)
		return;
	g_bLayersFolded = fold;
	WndMain_PlaceSidePanel();
	RECT full = WndMain_SideFull();
	InvalidateRect(g_hwndMain, &full, TRUE);
	UpdateWindow(g_hwndMain);
}

/*
==================
WndMain_SelectionChanged

switch the panel when a different sort of thing gets selected: faces open
Surfaces, entities open Entities. otherwise the tab stays where it is
==================
*/
void WndMain_SelectionChanged()
{
	static int last = -1;
	int tab = -1;

	if (Selection::NumFaces())
		tab = SIDE_SURFACES;
	else if (Selection::HasBrushes() && !g_brSelectedBrushes.Next()->owner->IsWorld())
		tab = SIDE_ENTITIES;

	// picking faces to texture them leaves the Textures tab where it is
	if (tab != last && tab != -1 && !(tab == SIDE_SURFACES && g_nSideTab == SIDE_TEXTURES))
		WndMain_ShowSideTab(tab, false);
	last = tab;
}

/*
==================
WndMain_SwapGridCam
==================
*/
void WndMain_SwapGridCam()
{
	WndMain_SwapPanes(WndMain_PaneShowing(VIEW_PERSPECTIVE), WndMain_PaneShowing(VIEW_TOP));
}

static int WndMain_DividerAt(POINT p)
{
	if (!g_bDockReady)
		return DIV_NONE;

	RECT a = WndMain_DockArea();
	if (!PtInRect(&a, p))
		return DIV_NONE;

	if (g_nLayout == LAYOUT_C)
	{
		int x = DockLerp(a.left, a.right, g_dockC.main);
		if (abs(p.x - x) <= DOCK_GAP)
			return DIV_MAIN;
		int lb = WndMain_LayersBottom();
		if (p.x > x && p.y >= lb && p.y < lb + DOCK_GAP)
			return DIV_LAYERS;
		if (p.x > x && g_nSideTab == SIDE_TEXTURES && !g_texListHidden)
		{
			RECT side = WndMain_SideArea();
			int gap = side.left + WndTexList_Width(side.right - side.left, g_nTexListW);
			if (p.y > side.top + SIDE_TABHEIGHT + TEXSTRIP_H && p.y < side.bottom - TEXSEARCH_H && p.x >= gap - 1 && p.x <= gap + DOCK_GAP)
				return DIV_TEXLIST;
		}
		if (false)	// the Surfaces/Textures splitter went with the Textures tab
		{
			int split = WndMain_SurfSplit();
			if (p.y >= split && p.y < split + SIDE_HEADER)
				return DIV_TOPGRID;
		}
		return p.x < x && g_bDockConsole && abs(p.y - DockLerp(a.top, a.bottom, g_dockC.console)) <= DOCK_GAP ? DIV_CONSOLE : DIV_NONE;
	}

	if (g_nLayout == LAYOUT_A)
	{
		int bot = g_bDockConsole ? DockLerp(a.top, a.bottom, g_dockA.console) : a.bottom;
		if (g_bDockConsole && abs(p.y - bot) <= DOCK_GAP)
			return DIV_CONSOLE;
		if (p.y > bot)
			return DIV_NONE;
		if (abs(p.x - DockLerp(a.left, a.right, g_dockA.main)) <= DOCK_GAP)
			return DIV_MAIN;
		return abs(p.y - DockLerp(a.top, bot, g_dockA.topgrid)) <= DOCK_GAP ? DIV_TOPGRID : DIV_NONE;
	}

	int x = DockLerp(a.left, a.right, g_dock.main);
	if (abs(p.x - x) <= DOCK_GAP)
		return DIV_MAIN;
	if (p.x < x)
		return g_bDockConsole && abs(p.y - DockLerp(a.top, a.bottom, g_dock.console)) <= DOCK_GAP ? DIV_CONSOLE : DIV_NONE;

	int mid = DockLerp(a.top, a.bottom, g_dock.topgrid);
	if (abs(p.y - mid) <= DOCK_GAP)
		return DIV_TOPGRID;
	if (p.y > mid && abs(p.x - DockLerp(x, a.right, g_dock.lowgrids)) <= DOCK_GAP)
		return DIV_LOWGRIDS;
	return DIV_NONE;
}

static void WndMain_DragDivider(POINT p)
{
	RECT a = WndMain_DockArea();
	if (a.right <= a.left || a.bottom <= a.top)
		return;

	int x = DockLerp(a.left, a.right, g_dock.main);
	float fx = (float)(p.x - a.left) / (a.right - a.left);
	float fy = (float)(p.y - a.top) / (a.bottom - a.top);
	float *target = nullptr;
	float f = fy;

	if (g_nLayout == LAYOUT_C && g_nDragDivider == DIV_TEXLIST)
	{
		RECT side = WndMain_SideArea();
		g_nTexListW = WndTexList_Width(side.right - side.left, max(1, (int)(p.x - side.left - DOCK_GAP / 2)));
		WndMain_PlaceSidePanel();
		InvalidateRect(g_hwndMain, &side, TRUE);
		UpdateWindow(g_hwndMain);
		return;
	}

	if (g_nLayout == LAYOUT_C && g_nDragDivider == DIV_LAYERS)
	{
		RECT full = WndMain_SideFull();
		g_bLayersFolded = false;	// dragging opens it again
		g_fLayersSplit = max(0.05f, min(0.9f, (float)(p.y - full.top - DOCK_GAP / 2) / max(1, (int)(full.bottom - full.top))));
		WndMain_PlaceSidePanel();
		InvalidateRect(g_hwndMain, &full, TRUE);
		UpdateWindow(g_hwndMain);
		return;
	}

	if (g_nLayout == LAYOUT_C && g_nDragDivider == DIV_TOPGRID)
	{
		RECT side = WndMain_SideArea();
		g_bTexFolded = false;	// dragging the heading opens it again
		g_nSurfHeight = max(40, (int)(p.y - side.top - SIDE_TABHEIGHT - SIDE_HEADER / 2));
		g_nSurfHeight = WndMain_SurfSplit() - side.top - SIDE_TABHEIGHT;	// within limits
		WndMain_PlaceSidePanel();	// nothing else moves
		side.top += SIDE_TABHEIGHT;
		InvalidateRect(g_hwndMain, &side, TRUE);
		UpdateWindow(g_hwndMain);
		return;
	}

	// keep the side panel wide enough to use
	if (g_nLayout == LAYOUT_C && g_nDragDivider == DIV_MAIN)
		fx = min(fx, 1.0f - 300.0f / (a.right - a.left));

	// in viewport A the horizontal split is a fraction of the space above the console
	if (g_nLayout == LAYOUT_A && g_nDragDivider == DIV_TOPGRID && g_bDockConsole)
		f = fy / g_dockA.console;

	switch (g_nDragDivider)
	{
	case DIV_MAIN:		target = &Dock().main; f = fx; break;
	case DIV_CONSOLE:	target = &Dock().console; break;
	case DIV_TOPGRID:	target = &Dock().topgrid; break;
	case DIV_LOWGRIDS:	target = &g_dock.lowgrids; f = (float)(p.x - x) / max(1, (int)(a.right - x)); break;
	default: return;
	}
	*target = max(0.1f, min(0.95f, f));
	WndMain_ApplyDock();
}

/*
==============
WndMain_ToggleConsole
=============
*/
void WndMain_ToggleConsole()
{
	g_bDockConsole = !g_bDockConsole;
	WndMain_ApplyDock();
	if (g_bDockConsole)
		g_wndConsole->ScrollToEnd();
}

/*
==============
WndMain_ConsoleShown
=============
*/
bool WndMain_ConsoleShown() { return g_bDockConsole; }

/*
==============
WndMain_DefaultLayout

switches viewport layouts; each one keeps its own sizes. picking the layout
that's already up resets it
==============
*/
void WndMain_DefaultLayout(int nStyle)
{
	int layout = nStyle >= 0 && nStyle < NUM_LAYOUTS ? nStyle : LAYOUT_C;
	if (layout == g_nLayout)
	{
		if (layout == LAYOUT_A)
			g_dockA = g_defaultDockA;
		else if (layout == LAYOUT_C)
		{
			g_dockC = g_defaultDockC;
			g_nSurfHeight = 0;
		}
		else
			g_dock = { 0.565f, 0.87f, 0.54f, 0.5f };
		g_bDockConsole = true;
		memcpy(g_panes[layout], g_defaultPanes[layout], sizeof(g_panes[layout]));
	}
	g_nLayout = layout;
	WndMain_ApplyDock();
}

int WndMain_Layout() { return g_nLayout; }

/*
==============
WndMain_SaveWindowStates
==============
*/
bool WndMain_SaveWindowStates()
{
	Sys_RegistrySaveInfo("DockSplits", &g_dock, sizeof(g_dock));
	Sys_RegistrySaveInfo("DockSplitsA", &g_dockA, sizeof(g_dockA));
	Sys_RegistrySaveInfo("DockLayout", &g_nLayout, sizeof(g_nLayout));
	Sys_RegistrySaveInfo("DockPanes", g_panes, sizeof(g_panes));
	Sys_RegistrySaveInfo("DockSplitsC", &g_dockC, sizeof(g_dockC));
	Sys_RegistrySaveInfo("DockTab", &g_nSideTab, sizeof(g_nSideTab));
	Sys_RegistrySaveInfo("DockLayersSplit", &g_fLayersSplit, sizeof(g_fLayersSplit));
	Sys_RegistrySaveInfo("DockLayersFolded", &g_bLayersFolded, sizeof(g_bLayersFolded));
	Sys_RegistrySaveInfo("DockTexListW", &g_nTexListW, sizeof(g_nTexListW));
	Sys_RegistrySaveInfo("DockSurfHeight", &g_nSurfHeight, sizeof(g_nSurfHeight));
	Sys_RegistrySaveInfo("DockTexFolded", &g_bTexFolded, sizeof(g_bTexFolded));
	Sys_RegistrySaveInfo("DockConsole", &g_bDockConsole, sizeof(g_bDockConsole));
	WndMain_TexFloatSave();
	for (auto wvIt = Window::windex.begin(); wvIt != Window::windex.end(); ++wvIt)
		(*wvIt)->SavePosition();
	WndMain_SaveRebarPositions();
	// TODO: save status bar visibility

	RECT rc;
	GetWindowRect(g_hwndMain, &rc);
	return Sys_RegistrySaveInfo("MainWindow", &rc, sizeof(rc));
}

/*
==============
WndMain_LoadStateForWindow
==============
*/
bool WndMain_LoadStateForWindow(HWND hWnd, const char *pszName)
{
	RECT rc;
	LONG lSize = sizeof(rc);

	if (Sys_RegistryLoadInfo(pszName, &rc, &lSize))
	{
		if (rc.left < 0)
			rc.left = 0;
		if (rc.top < 0)
			rc.top = 0;
		if (rc.right < rc.left + 16)
			rc.right = rc.left + 16;
		if (rc.bottom < rc.top + 16)
			rc.bottom = rc.top + 16;

		MoveWindow(hWnd, rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, FALSE);
		return true;
	}

	return false;
}


/*
============
WndMain_WindowForPoint
============
*/
HWND WndMain_WindowForPoint(POINT point)
{
	HWND hwnd;

	// floating inspectors aren't children of the main window
	hwnd = GetAncestor(WindowFromPoint(point), GA_ROOT);
	if (hwnd == g_wndTexture->wHwnd || hwnd == g_wndEntity->wHwnd || (hwnd && (hwnd == g_hwndSurfaceDlg || hwnd == g_hwndTexPick)))
		return hwnd;

	ScreenToClient(g_hwndMain, &point);
	hwnd = ChildWindowFromPointEx(g_hwndMain, point, CWP_SKIPINVISIBLE);

	return hwnd;
}


/*
==================
WndMain_UpdateWindows
==================
*/
void WndMain_UpdateWindows(int bits)
{
	g_nUpdateBits |= bits;
}

/*
==================
WndMain_ForceUpdateWindows
==================
*/
void WndMain_ForceUpdateWindows(int bits)
{
	if (!bits)
		bits |= g_nUpdateBits;

	// redo target lines first so they're available to draw right away
	if (g_nUpdateBits & W_TARGETGRAPH)
		g_map.targetGraph.Refresh(g_map.entities);

	// ensure the layout is rebuilt if necessary even if the texture window isn't on top yet
	if (g_nUpdateBits & W_TEXTURE)
		g_vTexture.Arrange();

	// update any windows now
	for (auto wIt = Window::windex.begin(); wIt != Window::windex.end(); ++wIt)
	{
		if ((*wIt)->vbits & g_nUpdateBits)
			(*wIt)->ForceUpdate();
	}

	if (g_nUpdateBits & W_TITLE)
		WndMain_UpdateTitle();
	if (g_nUpdateBits & W_SURF)
		WndSurf_UpdateUI();
	if (g_nUpdateBits & (W_SCENE | W_ENTITY))
		WndLevel_Refresh();	// object counts
	if (g_nUpdateBits & W_TEXTURE)
		WndTexList_Refresh();
	g_nUpdateBits = 0;
}

/*
==================
WndMain_CreateViews
==================
*/
void WndMain_CreateViews()
{
	Log::Print("Creating windows\n");
	g_wndConsole = new WndConsole();
	g_wndConsole->Initialize();

	g_wndCamera = new WndCamera();
	g_wndCamera->Initialize();
	for (int i = 0; i < 3; i++)
	{
		g_wndGrid[i] = new WndGrid();
		g_wndGrid[i]->Initialize(i);
	}
	g_wndZ = new WndZChecker();
	g_wndZ->Initialize();

	g_wndTexture = new WndTexture();
	g_wndTexture->Initialize();
	g_wndEntity = new WndEntity();
	g_wndEntity->Initialize();

	/*
	// this could happen just fine in window create, but delaying wglShareLists fixes
	// troubles in some contexts (namely the GLX emulation in WINE)
	// TODO: write new fantasy renderer that doesn't rely on crufty old stuff like wglShareLists
	g_wndCamera->ShareLists();
	for (int i = 0; i < 3; i++)
		g_wndGrid[i]->ShareLists();
	g_wndZ->ShareLists();
	g_wndTexture->ShareLists();
	*/
	LONG lSize = sizeof(g_dock);
	dockSplit_t saved;
	if (Sys_RegistryLoadInfo("DockSplits", &saved, &lSize))
		g_dock = saved;
	lSize = sizeof(saved);
	if (Sys_RegistryLoadInfo("DockSplitsA", &saved, &lSize))
		g_dockA = saved;
	int layout;
	lSize = sizeof(layout);
	if (Sys_RegistryLoadInfo("DockLayout", &layout, &lSize))
		g_nLayout = layout >= 0 && layout < NUM_LAYOUTS ? layout : LAYOUT_C;
	lSize = sizeof(saved);
	if (Sys_RegistryLoadInfo("DockSplitsC", &saved, &lSize))
		g_dockC = saved;
	int tab;
	lSize = sizeof(tab);
	if (Sys_RegistryLoadInfo("DockTab", &tab, &lSize) && tab >= 0 && tab < NUM_SIDETABS)
		g_nSideTab = tab;
	int texListW;
	lSize = sizeof(texListW);
	if (Sys_RegistryLoadInfo("DockTexListW", &texListW, &lSize) && texListW >= 0 && texListW < 2000)
		g_nTexListW = texListW;
	bool layersFolded;
	lSize = sizeof(layersFolded);
	if (Sys_RegistryLoadInfo("DockLayersFolded", &layersFolded, &lSize))
		g_bLayersFolded = layersFolded;
	float layersSplit;
	lSize = sizeof(layersSplit);
	if (Sys_RegistryLoadInfo("DockLayersSplit", &layersSplit, &lSize) && layersSplit > 0.0f && layersSplit < 1.0f)
		g_fLayersSplit = layersSplit;
	int height;
	lSize = sizeof(height);
	if (Sys_RegistryLoadInfo("DockSurfHeight", &height, &lSize))
		g_nSurfHeight = height;
	bool folded;
	lSize = sizeof(folded);
	if (Sys_RegistryLoadInfo("DockTexFolded", &folded, &lSize))
		g_bTexFolded = folded;
	int panes[NUM_LAYOUTS][NUM_VIEWS];
	memcpy(panes, g_panes, sizeof(panes));	// older saves only have A and B
	lSize = sizeof(panes);
	if (Sys_RegistryLoadInfo("DockPanes", panes, &lSize))
	{
		// only accept it if each layout names every view once
		bool good = true;
		for (int i = 0; i < NUM_LAYOUTS; i++)
		{
			int seen = 0;
			for (int j = 0; j < NUM_VIEWS; j++)
				if (panes[i][j] >= 0 && panes[i][j] < NUM_VIEWS)
					seen |= 1 << panes[i][j];
			good = good && seen == (1 << NUM_VIEWS) - 1;
		}
		if (good)
			memcpy(g_panes, panes, sizeof(g_panes));
	}
	bool shown;
	lSize = sizeof(shown);
	if (Sys_RegistryLoadInfo("DockConsole", &shown, &lSize))
		g_bDockConsole = shown;
	g_bDockReady = true;
	WndMain_ApplyDock();
	WndMain_SetInspectorMode(W_CONSOLE);
}





/*
=============================================================

MAIN WINDOW

=============================================================
*/

/*
==================
WndMain_UpdateTitle
==================
*/
void WndMain_UpdateTitle()
{
	SetWindowText(g_hwndMain, 
		_S("%s - [%s%s]") 
		<< g_qeAppName
		<< (g_map.hasFilename ? g_map.name : "unnamed")
		<< (g_cmdQueue.IsModified() ? " *" : ""));
}

/*
============
WMain_WndProc
============
*/
LONG WINAPI WMain_WndProc(
	HWND	hWnd,	// handle to window
	UINT	uMsg,	// message
	WPARAM	wParam,	// first message parameter
	LPARAM	lParam 	// second message parameter
)
{
	RECT	rect;
	LPTOOLTIPTEXT	lpToolTipText;
	char	szToolTip[128];
	time_t	lTime;
	//int		i, nBandIndex;	// sikk - Save Rebar Band Info

	GetClientRect(hWnd, &rect);

	switch (uMsg)
	{
	case Theme::UahDrawMenu:
		Theme::DrawMenuBar(hWnd, (Theme::uahMenu_t*)lParam);
		return TRUE;

	case Theme::UahDrawMenuItem:
		Theme::DrawMenuItem((Theme::uahItem_t*)lParam);
		return TRUE;

	case WM_NCPAINT:
	case WM_NCACTIVATE:
	{
		LRESULT r = DefWindowProc(hWnd, uMsg, wParam, lParam);
		Theme::HideMenuLine(hWnd);
		return r;
	}

	case WM_TIMER:	// autosave check once a second, animated textures five times
		if (wParam == QE_TIMERANIM)
		{
			extern bool g_bAnimModelsDrawn;
			if (Textures::animate && Textures::animDrawn)
				WndMain_UpdateWindows(W_CAMERA | W_TEXTURE);
			else if (g_bAnimModelsDrawn)
				WndMain_UpdateWindows(W_CAMERA);
			g_bAnimModelsDrawn = false;
			Textures::animDrawn = false;
			return 0;
		}
		QE_CheckAutoSave();
		return 0;

	case WM_DESTROY:
		if (g_map.hasFilename)
			MapState::Store(g_map.name);
		WndMain_DestroyMRU();
		g_qeconfig.Save();
		PostQuitMessage(0);
		KillTimer(hWnd, QE_TIMERAUTOSAVE);
		return 0;

	case WM_CREATE:
		g_hwndMain = hWnd;
		WndMain_CreateMRU();
		return 0;

	case WM_SIZE:
		// resize the status window
		MoveWindow(g_hwndStatus, -100, 100, 10, 10, true);
		// stretch the toolbar strip across the whole window
		if (g_hwndRebar)
		{
			RECT rb;
			GetWindowRect(g_hwndRebar, &rb);
			MoveWindow(g_hwndRebar, 0, 0, LOWORD(lParam), rb.bottom - rb.top, TRUE);
			WndMain_PackRebar();	// lays the bands out again for the new width
		}
		WndMain_ApplyDock();
		return 0;

	case WM_SETCURSOR:
	{
		POINT p;
		GetCursorPos(&p);
		ScreenToClient(hWnd, &p);
		if ((HWND)wParam == hWnd && WndMain_OverTexFold(p))
		{
			SetCursor(LoadCursor(NULL, IDC_HAND));
			return TRUE;
		}
		int div = (HWND)wParam == hWnd ? WndMain_DividerAt(p) : DIV_NONE;
		if (div == DIV_NONE)
			break;
		SetCursor(LoadCursor(NULL, (div == DIV_MAIN || div == DIV_LOWGRIDS || div == DIV_TEXLIST) ? IDC_SIZEWE : IDC_SIZENS));
		return TRUE;
	}

	case WM_ERASEBKGND:
		if (g_bDockReady)
			return 1;		// WM_PAINT covers everything
		break;

	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(hWnd, &ps);
		WndMain_PaintDividers(dc);
		WndMain_PaintSideTabs(dc);
		EndPaint(hWnd, &ps);
		return 0;
	}

	case WM_LBUTTONDOWN:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		if (g_nLayout == LAYOUT_C)
		{
			for (int i = 0; i < NUM_SIDETABS; i++)
			{
				RECT r = WndMain_SideTabRect(i);
				if (PtInRect(&r, p))
				{
					SetFocus(g_hwndMain);	// hotkeys keep working
					WndMain_ShowSideTab(i, false);
					return 0;
				}
			}
		}
		if (WndMain_OverTexFold(p))
		{
			g_bTexFolded = !g_bTexFolded;
			WndMain_PlaceSidePanel();
			RECT side = WndMain_SideArea();
			InvalidateRect(g_hwndMain, &side, TRUE);
			return 0;
		}
		g_nDragDivider = WndMain_DividerAt(p);
		if (g_nDragDivider == DIV_NONE)
			break;
		SetCapture(hWnd);
		return 0;
	}

	case WM_LBUTTONUP:
		if (g_nDragDivider == DIV_NONE)
			break;
		ReleaseCapture();
		return 0;

	case WM_CAPTURECHANGED:
		g_nDragDivider = DIV_NONE;
		break;

	case WM_SYSCOMMAND:
		if (wParam == SC_KEYMENU && !lParam && ManipTool::swallowAltMenu)
		{
			ManipTool::swallowAltMenu = false;
			return 0;
		}
		break;	// default handling

	case WM_CLOSE:
		// call destroy window to cleanup and go away
		if (!ConfirmModified())
			return TRUE;

		WndMain_SaveWindowStates();

		time(&lTime);	// sikk - Print current time for logging purposes
		Log::Print(_S("\nSession Stopped: %s")<< ctime(&lTime));

		// TODO:
		// at program quit, the static slab lists are emptied before the global command queue
		// object is destroyed, so commands can't clean up any of their data
		g_cmdQueue.Clear();		// so we're doing this for now, until I come back and 
								// figure out why, ie forever

		DestroyWindow(hWnd);
		return 0;

	case WM_ENTERMENULOOP:
		Theme::DarkMenus();		// re-assert the dark menu theme; the popups have turned up blank white once
		return DefWindowProc(hWnd, uMsg, wParam, lParam);

	case WM_INITMENUPOPUP:
		WndMain_UpdateMenu();	// sikk - Update Menu & Toolbar Items
		return 0;

	case WM_NOTIFY:
		switch (((LPNMHDR)lParam)->code)
		{
			// sikk---> Tooltip 
		case TTN_NEEDTEXT:
			// Display tool tip text.
			lpToolTipText = (LPTOOLTIPTEXT)lParam;
			LoadString(g_qeglobals.d_hInstance,
				lpToolTipText->hdr.idFrom,	// string ID == cmd ID
				szToolTip,
				sizeof(szToolTip));
			{	// the tooltip reads the text after this function returns: a local buffer is gone by then (cut-off tips in Release)
				static char s_tip[128];
				strncpy(s_tip, szToolTip, sizeof(s_tip) - 1);
				s_tip[sizeof(s_tip) - 1] = 0;
				lpToolTipText->lpszText = s_tip;
			}
			break;
			// <---sikk

		case RBN_BEGINDRAG:	// sikk - Rebar (to handle movement)
			break;
		case RBN_HEIGHTCHANGE:
			WndMain_ApplyDock();
			WndMain_RedrawRebar();
			break;
		case RBN_ENDDRAG:		// dropped in a new place: lay the rows out again
			WndMain_PackRebar();
			WndMain_RedrawRebar();
			break;
		case RBN_CHILDSIZE:		// a band moved or resized, during a drag too
		case RBN_LAYOUTCHANGED:
			WndMain_RedrawRebar();
			break;

		case TBN_HOTITEMCHANGE:	// sikk - For Toolbar Button Highlighting
			break;

		default:
			return TRUE;
			break;
		}
		return 0;

	case WM_KEYDOWN:
		if (Tool::HandleInput(uMsg, wParam, lParam))
			return 0;
		return QE_KeyDown(wParam, lParam);
		/*case WM_KEYUP:
			if (Tool::HandleInput(uMsg, wParam, lParam))
				return 0;
			return QE_KeyUp(wParam);
		*/
	case WM_MOUSEMOVE:
		if (g_nDragDivider != DIV_NONE)
		{
			POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			WndMain_DragDivider(p);
			return 0;
		}
		if (Tool::HandleInput(uMsg, wParam, lParam))
			return 0;
		return 1;
	case WM_COMMAND:
		if (Tool::HandleInput(uMsg, wParam, lParam))
			return 0;
		return WndMain_Command(hWnd, wParam, lParam);
	default:
		break;
	}
	/*
	// lunaran: give tools a last chance to interpret key/mouse/menu inputs
	if (Tool::FilterInput(uMsg))
	{
		if (Tool::HandleInput(uMsg, wParam, lParam))
			return FALSE;

		if (uMsg == WM_KEYDOWN)
			return QE_KeyDown(wParam, lParam);
		//else if (uMsg == WM_KEYUP)
		//	return QE_KeyUp(wParam);
		else if (uMsg == WM_COMMAND)
			return WndMain_Command(hWnd, wParam, lParam);
	}
	*/
	return DefWindowProc(hWnd, uMsg, wParam, lParam);
}


/*
==============
WndMain_Create
==============
*/
void WndMain_Create()
{
	WNDCLASS	wc;
	//int			i;
	HMENU		hMenu;
	HINSTANCE hInstance = g_qeglobals.d_hInstance;

	/* Register the main class */
	memset(&wc, 0, sizeof(wc));

	wc.style = 0;
	wc.lpfnWndProc = (WNDPROC)WMain_WndProc;
	wc.cbClsExtra = 0;
	wc.cbWndExtra = 0;
	wc.hInstance = hInstance;
	wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(IDI_ICON1));	// sikk - MainFrame Icon (pretty)
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.hbrBackground = Theme::Brush(Theme::Panel);
	Theme::DarkMenus();
	Theme::LoadFonts(hInstance);
	wc.lpszMenuName = MAKEINTRESOURCE(IDR_MENU1);
	wc.lpszClassName = MAIN_WINDOW_CLASS;

	if (!RegisterClass(&wc))
		Error("Main_Register: Failed.");

	g_nScreenWidth = GetSystemMetrics(SM_CXFULLSCREEN);
	g_nScreenHeight = GetSystemMetrics(SM_CYFULLSCREEN);

	g_hwndMain = CreateWindow(MAIN_WINDOW_CLASS,		// registered class name
		"eQuakEd",													// window name
		QE3_MAIN_STYLE,												// window style
		0, 0,														// position of window
		g_nScreenWidth, g_nScreenHeight + GetSystemMetrics(SM_CYSIZE),	// window size
		0,															// parent or owner window
		0,															// menu or child-window identifier
		hInstance,													// application instance
		NULL);														// window-creation data

	if (!g_hwndMain)
		Error("Could not create Main Window.");
	Window::DarkTitleBar(g_hwndMain);

	// autosave timer
	SetTimer(g_hwndMain, QE_TIMERAUTOSAVE, 1000, NULL);
	SetTimer(g_hwndMain, QE_TIMERANIM, 100, NULL);
	WndMain_UpdateTitle();

#ifdef _DEBUG
	g_qeAppName = "eQuakEd " QE_VERSION_STRING " DEBUG";
#else
	g_qeAppName = "eQuakEd " QE_VERSION_STRING;
#endif

	WndMain_LoadStateForWindow(g_hwndMain, "MainWindow");

	WndMain_CreateReBar(g_hwndMain, hInstance);
	WndMain_CreateStatusBar(g_hwndMain);

	{
		extern bool g_bShowModels;
		bool shown;
		long size = sizeof(shown);
		if (Sys_RegistryLoadInfo("ShowModels", &shown, &size))
			g_bShowModels = shown;
		size = sizeof(shown);
		if (Sys_RegistryLoadInfo("AnimTextures", &shown, &size))
			Textures::animate = shown;
		extern bool g_bShowLights, g_bShowLightModels;
		size = sizeof(shown);
		if (Sys_RegistryLoadInfo("ShowLights", &shown, &size))
			g_bShowLights = shown;
		size = sizeof(shown);
		if (Sys_RegistryLoadInfo("ShowLightModels", &shown, &size))
			g_bShowLightModels = shown;
		extern bool g_bAnimModels;
		size = sizeof(shown);
		if (Sys_RegistryLoadInfo("AnimModels", &shown, &size))
			g_bAnimModels = shown;
		extern bool g_bBoxEntities;
		size = sizeof(shown);
		if (Sys_RegistryLoadInfo("BoxEntities", &shown, &size))
			g_bBoxEntities = shown;
		extern bool g_bShowFaceGrid;
		size = sizeof(shown);
		if (Sys_RegistryLoadInfo("ShowFaceGrid", &shown, &size))
			g_bShowFaceGrid = shown;
		extern bool g_bFenceAlpha;
		size = sizeof(shown);
		if (Sys_RegistryLoadInfo("FenceAlpha", &shown, &size))
			g_bFenceAlpha = shown;
		extern bool g_bGraySelTex;
		size = sizeof(shown);
		if (Sys_RegistryLoadInfo("GraySelTex", &shown, &size))
			g_bGraySelTex = shown;
		extern bool g_bGrayLight;
		size = sizeof(shown);
		if (Sys_RegistryLoadInfo("GrayLight", &shown, &size))
			g_bGrayLight = shown;
	}

	if ((hMenu = GetMenu(g_hwndMain)) != 0)
	{
		WndMain_UpdateMenuFilters(hMenu);
		// by default all of these are checked because that's how they're defined in the menu editor

		if (g_cfgEditor.CubicClip)
		{
			CheckMenuItem(hMenu, ID_VIEW_CUBICCLIP, MF_CHECKED);
			SendMessage(g_hwndToolbar[10], TB_CHECKBUTTON, (WPARAM)ID_VIEW_CUBICCLIP,
				(g_cfgEditor.CubicClip ? (LPARAM)true : (LPARAM)false));
		}
	}

	ShowWindow(g_hwndMain, SW_SHOWMAXIMIZED);	// sikk - changed from "SW_SHOWDEFAULT" (personal preference)

	WndMain_CreateViews();
}