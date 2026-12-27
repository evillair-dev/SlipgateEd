//==============================
//	WndMain.cpp
//==============================

#include "pre.h"
#include <algorithm>
#include <dwmapi.h>
#include "qe3.h"
#include "Prefabs.h"
#include "Theme.h"
#include "WndMain.h"
#include "ImGuiHost.h"
#include "WndCamera.h"
#include "WndGrid.h"
#include "GridView.h"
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
#include "Outliner.h"
#include "ExtCmd.h"
#include "Keys.h"
#include "WndTexList.h"
#include "TexImages.h"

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
Splash_Scale

w x h RGBA to ww x wh BGRA with premultiplied alpha, which UpdateLayeredWindow wants. each new pixel averages
the ones it covers. weighed by their alpha, so the see-through edge gets no fringe
============
*/
static void Splash_Scale(const std::vector<unsigned char> &src, int w, int h, unsigned char *dst, int ww, int wh)
{
	struct Span { int first; std::vector<float> weight; };
	auto spans = [](int from, int to)
	{
		std::vector<Span> out(to);
		const float step = (float)from / to, reach = max(step, 1.0f);
		for (int i = 0; i < to; i++)
		{
			const float mid = (i + 0.5f) * step - 0.5f;
			const int a = max(0, (int)ceilf(mid - reach)), b = min(from - 1, (int)floorf(mid + reach));
			float sum = 0;
			out[i].first = a;
			for (int k = a; k <= b; k++)
			{
				out[i].weight.push_back(max(0.0f, 1.0f - fabsf(k - mid) / reach));
				sum += out[i].weight.back();
			}
			for (float &f : out[i].weight)
				f /= sum;
		}
		return out;
	};
	const std::vector<Span> cols = spans(w, ww), rows = spans(h, wh);

	std::vector<float> wide((size_t)ww * h * 4);	// scaled across, then down
	for (int y = 0; y < h; y++)
		for (int x = 0; x < ww; x++)
		{
			float *o = &wide[((size_t)y * ww + x) * 4];
			const unsigned char *p = &src[((size_t)y * w + cols[x].first) * 4];
			for (float f : cols[x].weight)
			{
				const float a = f * p[3];
				o[0] += a * p[2] / 255;
				o[1] += a * p[1] / 255;
				o[2] += a * p[0] / 255;
				o[3] += a;
				p += 4;
			}
		}
	std::vector<float> line((size_t)ww * 4);
	for (int y = 0; y < wh; y++)
	{
		std::fill(line.begin(), line.end(), 0.0f);
		for (size_t k = 0; k < rows[y].weight.size(); k++)
		{
			const float f = rows[y].weight[k], *p = &wide[(rows[y].first + k) * ww * 4];
			for (int i = 0; i < ww * 4; i++)
				line[i] += f * p[i];
		}
		for (int i = 0; i < ww * 4; i++)
			*dst++ = (unsigned char)min(255, (int)(line[i] + 0.5f));
	}
}

/*
============
Splash_Show

splash.png with its own transparency: a layered window takes its size and pixels from here and needs no WM_PAINT
============
*/
static void Splash_Show(HWND hwnd)
{
	SetWindowLong(hwnd, GWL_EXSTYLE, GetWindowLong(hwnd, GWL_EXSTYLE) | WS_EX_LAYERED);	// nothing shows until it has an image

	HRSRC res = FindResourceA(g_qeglobals.d_hInstance, MAKEINTRESOURCEA(IDB_SPLASH), (LPCSTR)RT_RCDATA);
	HGLOBAL mem = res ? LoadResource(g_qeglobals.d_hInstance, res) : NULL;
	std::vector<unsigned char> rgba;
	int w, h;
	if (!mem || !TexImages::Decode(LockResource(mem), SizeofResource(g_qeglobals.d_hInstance, res), w, h, rgba))
		return;

	// the window keeps the template's width (341 dialog units, so it follows the screen's scaling)
	// and takes the image's aspect for its height
	RECT rc;
	GetClientRect(hwnd, &rc);
	SIZE size = { rc.right, MulDiv(rc.right, h, w) };
	MONITORINFO mi = { sizeof(mi) };
	GetMonitorInfo(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi);
	POINT pos = { (mi.rcWork.left + mi.rcWork.right - size.cx) / 2, (mi.rcWork.top + mi.rcWork.bottom - size.cy) / 2 };

	BITMAPINFO bi = {};
	bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
	bi.bmiHeader.biWidth = size.cx;
	bi.bmiHeader.biHeight = -size.cy;	// top row first
	bi.bmiHeader.biPlanes = 1;
	bi.bmiHeader.biBitCount = 32;
	void *bits = NULL;
	HBITMAP bmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, &bits, NULL, 0);
	if (!bmp)
		return;
	Splash_Scale(rgba, w, h, (unsigned char*)bits, size.cx, size.cy);

	HDC dc = CreateCompatibleDC(NULL);
	HGDIOBJ old = SelectObject(dc, bmp);
	POINT zero = { 0, 0 };
	BLENDFUNCTION blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
	ShowWindow(hwnd, SW_SHOW);	// first, so the image is on screen at once: no messages are handled while the editor loads
	UpdateLayeredWindow(hwnd, NULL, &pos, &size, dc, &zero, 0, &blend, ULW_ALPHA);
	SelectObject(dc, old);
	DeleteDC(dc);
	DeleteObject(bmp);
}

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
		Splash_Show(hwndDlg);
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
bool	WndMain_CustomEntity();

/*
==================
WndMain_SetInspectorMode

console is docked; textures and entities are floating windows
which only the user (or the entity color picker) opens
==================
*/
void WndMain_SetInspectorMode(int nType)
{
	if (nType == W_ENTITY && WndMain_CustomEntity())
		;
	else if (nType == W_ENTITY && WndMain_Layout() == LAYOUT_C)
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
#define TAB_SEP 4	// between the tabs of one pane, like the gaps between panes
#define CLOSE_W 18	// the X at the right end of each pane header
#define TREE_GAP 4	// the split panes: a thin dark gap between them, Blender style
#define TOP_EDGE 2	// dark border between the toolbar and the views, and along the top

enum { DIV_NONE, DIV_MAIN, DIV_CONSOLE, DIV_TOPGRID, DIV_LOWGRIDS, DIV_LAYERS, DIV_TEXLIST, DIV_ZCOL, DIV_CUSTOMX, DIV_CUSTOMY };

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
static bool	g_bDockZ = false;		// Z view docked down the left side (Alt+4)
static int	g_nZWidth = 80;			// its width in pixels, as dragged
static bool	g_bFloatViews = false;	// Float Windows: views, console and Z get their own frames
static int	g_nDragDivider = DIV_NONE;
#define ZCOL_MIN 40

// Float Windows does nothing in 3D + side panel (for now)
static bool WndMain_ViewsFloating() { return g_bFloatViews && g_nLayout != LAYOUT_C; }

// the windows and panels the custom layout tiles; the first four are the VIEW_ numbers
enum { M_CAM, M_TOP, M_FRONT, M_SIDE, M_Z, M_CONSOLE, M_TEX, M_ENT, M_LAYERS, M_SURF, M_OUTLINER, NUM_MEMBERS };
struct paneFrac_t { float l, t, r, b; };	// fractions of the dock area
struct customDock_t {
	paneFrac_t	rc[NUM_MEMBERS];
	BOOL		shown[NUM_MEMBERS];
	BOOL		placed[NUM_MEMBERS];	// has a spot, open or not
};
static customDock_t g_custom;
static bool	g_bCustomDock;		// Float Windows was turned off: the tiled layout replaces the preset's
static bool	g_bMembersDocked;	// it's applied right now (Textures and Entity are panes)
static bool	g_bTexFrameDocked;	// the Textures frame is a child of the main window
static float g_fHitEdge, g_fDragEdge;
static char	g_szCurPreset[32];	// name of the saved layout in use, checked under Presets
static BOOL	g_savedShown[NUM_MEMBERS] = { TRUE, TRUE, TRUE, TRUE, FALSE, TRUE, FALSE, FALSE, FALSE, FALSE, FALSE };	// open last session
static bool	g_bStartupShown = true;	// g_savedShown still to be applied
#define SNAP_PX 16
#define PANE_MIN 60

static bool WndMain_CustomActive() { return g_bCustomDock && !g_bFloatViews && g_nLayout != LAYOUT_C; }
bool WndMain_CustomLayoutOn() { return WndMain_CustomActive(); }
static void WndMain_PaintCustom(HDC dc);
static int WndMain_CustomDividerAt(POINT p);
static void WndMain_CustomDrag(POINT p);
static void WndMain_CustomShow(int m, bool show);
struct dockNode_t {
	bool	leaf;
	bool	vert;		// split left|right (else top/bottom)
	float	frac;		// share of the first child
	int		a, b;		// children
	int		member;		// leaf: the window showing
	int		ntabs;		// leaf: its windows, as tabs
	int		tabs[NUM_MEMBERS];
};
static std::vector<dockNode_t> g_tree;
static int	g_root = -1;
static RECT	g_paneRect[NUM_MEMBERS];
static int	g_nHoverTab = -1;	// the tab under the mouse: its text brightens
static int	g_nActivePane = -1;	// the docked window last clicked: its outline is orange	// from the last layout
struct splitGap_t { int node; RECT gap, area; };
static std::vector<splitGap_t> g_gaps;
static ImGuiShell *g_shell;	// draws the pane headers, tabs and grips over the dock area
static bool WndMain_ShellOn() { return g_shell && g_shell->wHwnd && IsWindowVisible(g_shell->wHwnd); }

static void Tree_Sync();
struct leafBox_t { int node; RECT r; };
static std::vector<leafBox_t> g_leaves;	// each pane with its tab strip, from the last layout
#define HEADER_H 20
#define PANE_PAD 3	// the 1px outline around each pane + a 2px border in the header color
#define PANE_TOP 2	// the same border between the tab strip and the view
#define PANE_ROUND 8
static void Tree_DoLayout();
static void WndMain_MemberMin(int m, int &w, int &h);
static int WndMain_MemberOf(HWND h);
static void WndMain_ViewTrade(int from, int to, int axis);
static HWND WndMain_MemberHwnd(int m);
static bool WndMain_MemberOpen(int m);
static bool Tree_Has(int m);
static bool Group_Takes(int m);
static void Group_Sync();
static void Group_Place();
static void Group_Save();
static bool Group_Showing();
static void Group_SelectTab(int m);

int WndMain_StatusHeight()
{
	RECT r;
	if (!g_hwndStatus || !IsWindow(g_hwndStatus) || !GetWindowRect(g_hwndStatus, &r))
		return 0;
	return r.bottom - r.top;
}

// everything between the toolbar (on any side) and the status bar, Z column included
static RECT WndMain_DockAreaFull()
{
	RECT area, toolbar;
	GetWindowRect(g_hwndRebar, &toolbar);
	GetClientRect(g_hwndMain, &area);
	area.top += TOP_EDGE;	// dark line under the menu, or under the toolbar
	area.bottom -= WndMain_StatusHeight();
	switch (WndMain_ToolbarPos())
	{
	case TOOLBAR_TOP:		area.top += toolbar.bottom - toolbar.top; break;
	case TOOLBAR_BOTTOM:	area.bottom -= toolbar.bottom - toolbar.top + TOP_EDGE; break;
	case TOOLBAR_LEFT:		area.left += toolbar.right - toolbar.left + TOP_EDGE; break;
	case TOOLBAR_RIGHT:		area.right -= toolbar.right - toolbar.left + TOP_EDGE; break;
	}
	return area;
}

RECT WndMain_DockAreaScreen()
{
	RECT a = WndMain_DockAreaFull();
	MapWindowPoints(g_hwndMain, NULL, (POINT*)&a, 2);
	return a;
}

// what's left for the views, console and side panel once the Z column is in
static RECT WndMain_DockArea()
{
	RECT a = WndMain_DockAreaFull();
	if (g_bDockZ && !WndMain_ViewsFloating() && !WndMain_CustomActive())
		a.left = min((int)a.right, (int)a.left + g_nZWidth + DOCK_GAP);
	return a;
}

// x of the middle of the gap right of the Z column
static int WndMain_ZDividerX() { return WndMain_DockAreaFull().left + g_nZWidth + DOCK_GAP / 2; }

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
	RedrawWindow(w->wHwnd, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);	// frames too: the console's scroll arrows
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

	RECT a = WndMain_DockArea(), full = WndMain_DockAreaFull(), client;
	GetClientRect(g_hwndMain, &client);
	int saved = SaveDC(dc);
	ExcludeClipRect(dc, full.left, full.top, full.right, full.bottom);
	Theme::Fill(dc, client, Theme::Panel);
	RestoreDC(dc, saved);
	RECT edge = full;	// the dark line along the top and beside the toolbar
	edge.top -= TOP_EDGE;
	switch (WndMain_ToolbarPos())
	{
	case TOOLBAR_BOTTOM:	edge.bottom += TOP_EDGE; break;
	case TOOLBAR_LEFT:		edge.left -= TOP_EDGE; break;
	case TOOLBAR_RIGHT:		edge.right += TOP_EDGE; break;
	}
	Theme::Fill(dc, edge, Theme::Edge);
	Theme::Fill(dc, full, Theme::Edge);

	const dockSplit_t &d = Dock();
	int x = DockLerp(a.left, a.right, d.main);
	int midY = (a.top + a.bottom) / 2;

	if (WndMain_CustomActive())
	{
		if (!WndMain_ShellOn())
			WndMain_PaintCustom(dc);
		return;
	}
	if (WndMain_ViewsFloating())
		return;		// nothing docked
	if (g_bDockZ)
		Theme::Grip(dc, WndMain_ZDividerX(), midY, true);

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
	{	// docked, the browser gets the thin frame the Entities boxes have: drawn by its GL
		// renderer, not a Windows border (that one lags behind when the panes move)
		extern bool g_texBrowserFrame;
		LONG style = GetWindowLong(g_wndTexture->wHwnd, GWL_STYLE);
		if (!g_texBrowserFrame || (style & WS_BORDER))
		{
			g_texBrowserFrame = true;
			SetWindowLong(g_wndTexture->wHwnd, GWL_STYLE, style & ~WS_BORDER);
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
	case WM_MOVING:
	case WM_SIZING:
		if (!g_bTexFrameDocked)
			WndMain_SnapFloating(wnd, (RECT*)lParam, msg == WM_SIZING ? (int)wParam : 0);
		return TRUE;
	case WM_NCRBUTTONUP:
		if (!g_bTexFrameDocked && WndMain_CaptionMenu(wnd, wParam, lParam))
			return 0;
		break;
	case WM_CONTEXTMENU:
		if (!g_bTexFrameDocked && WndMain_FrameContextMenu(wnd, lParam))
			return 0;
		break;
	case WM_NCHITTEST:
		if (int hit = WndMain_FloatHitTest(wnd, lParam))
			return hit;
		break;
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
	g_hwndTexFloat = CreateWindowExA(QE3_FLOAT_EXSTYLE, "eqdTexFloat", "Textures", QE3_FLOAT_STYLE,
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
	if (!g_hwndTexFloat || g_bTexFrameDocked)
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
	if (WndMain_CustomToggleCmd(ID_VIEW_TEXTURE))
		return;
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

/*
==============================================================================

	CUSTOM LAYOUT

	Float Windows off after arranging: every open window and panel tiles into
	the main window where it was, edges within SNAP_PX snapped together. edges
	that line up are one splitter, dragged together

==============================================================================
*/

// visible frame: Windows 10/11 pad sizable windows with an invisible border
static RECT WndMain_VisibleRect(HWND h)
{
	RECT r, v;
	GetWindowRect(h, &r);
	LONG style = GetWindowLong(h, GWL_STYLE);
	if ((style & WS_CHILD) || ((style & WS_THICKFRAME) && !(style & WS_CAPTION)))
		return r;	// docked, or our own frame (Window::FloatChrome): all of it shows
	// DWM answers in physical pixels, which only match ours when Windows isn't scaling the app
	if (SUCCEEDED(DwmGetWindowAttribute(h, 9, &v, sizeof(v)))	// DWMWA_EXTENDED_FRAME_BOUNDS
		&& v.left >= r.left && v.top >= r.top && v.right <= r.right && v.bottom <= r.bottom
		&& (v.right - v.left) * 4 > (r.right - r.left) * 3)
		return v;
	if (style & WS_THICKFRAME)
	{
		int f = GetSystemMetrics(SM_CXSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
		r.left += f;
		r.right -= f;
		r.bottom -= f;
	}
	return r;
}

/*
==================
WndMain_FloatHitTest

a few pixels inside a floating window's edges size it too: the frame alone is
hard to grab. 0 for the default answer
==================
*/
int WndMain_FloatHitTest(HWND h, LPARAM lParam)
{
	if (GetWindowLong(h, GWL_STYLE) & WS_CHILD)
		return 0;
	POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
	RECT c;
	GetClientRect(h, &c);
	MapWindowPoints(h, NULL, (POINT*)&c, 2);
	if (!PtInRect(&c, p))
		return 0;
	const int e = 5;
	bool l = p.x < c.left + e, r = p.x >= c.right - e, b = p.y >= c.bottom - e;
	if (b && l) return HTBOTTOMLEFT;
	if (b && r) return HTBOTTOMRIGHT;
	if (l) return HTLEFT;
	if (r) return HTRIGHT;
	if (b) return HTBOTTOM;
	return 0;
}

// move a floating window so its visible frame lands on want (screen)
static void WndMain_FitVisible(HWND h, const RECT &want)
{
	RECT r, v = WndMain_VisibleRect(h);
	GetWindowRect(h, &r);
	MoveWindow(h, want.left - (v.left - r.left), want.top - (v.top - r.top),
		(want.right - want.left) + (v.left - r.left) + (r.right - v.right),
		(want.bottom - want.top) + (v.top - r.top) + (r.bottom - v.bottom), TRUE);
}

static Window *WndMain_MemberWindow(int m)
{
	switch (m)
	{
	case M_Z:		return g_wndZ;
	case M_CONSOLE:	return g_wndConsole;
	case M_ENT:		return g_wndEntity;
	case M_OUTLINER:	return g_wndOutliner;
	case M_TEX:
	case M_LAYERS:
	case M_SURF:	return nullptr;	// plain frames, see WndMain_IsFrame
	}
	return WndMain_ViewWindow(m);	// M_CAM..M_SIDE are the VIEW_ numbers
}

static bool WndMain_IsFrame(int m) { return m == M_TEX || m == M_LAYERS || m == M_SURF; }
static bool WndMain_IsPanel(int m) { return m == M_TEX || m == M_ENT || m == M_LAYERS || m == M_SURF || m == M_OUTLINER; }

// the orange active outline only means something with more than one 2D/3D view open
bool WndMain_SeveralViews()
{
	int n = 0;
	for (int m = M_CAM; m <= M_SIDE; m++)
		n += WndMain_CustomActive() ? Tree_Has(m) : WndMain_MemberOpen(m);
	return n > 1;
}

// clicking into a docked window lights its pane's outline
static void WndMain_SetActivePane(POINT p)
{
	if (!WndMain_CustomActive())
		return;
	int hit = -1;
	for (int m = 0; m < NUM_MEMBERS; m++)
		if (PtInRect(&g_paneRect[m], p))
			hit = m;
	if (hit < 0 || hit == g_nActivePane)
		return;
	g_nActivePane = hit;
	InvalidateRect(g_hwndMain, NULL, FALSE);	// children are clipped: just the outlines
	if (WndMain_ShellOn())
		g_shell->Redraw();
}

// the Panels toolbar band underlines the buttons whose panel is open
void WndMain_UpdatePanelButtons()
{
	HWND tb = g_hwndToolbar[2];
	if (!tb || !g_bDockReady)
		return;
	static const int ids[] = { ID_VIEW_CONSOLE, ID_VIEW_ENTITY, ID_VIEW_TEXTURE, ID_TEXTURES_INSPECTOR, ID_VIEW_LEVEL };
	static const int members[] = { M_CONSOLE, M_ENT, M_TEX, M_SURF, M_LAYERS };
	for (int i = 0; i < 5; i++)
	{
		bool open = Group_Takes(members[i]) ? Group_Showing() : WndMain_CustomActive() ? Tree_Has(members[i]) : WndMain_MemberOpen(members[i]);	// a hidden tab is still open
		if (members[i] == M_SURF && !open && g_hwndSurfaceDlg)
			open = IsWindowVisible(g_hwndSurfaceDlg) != 0;	// docked in the side panel
		bool was = (SendMessage(tb, TB_GETSTATE, ids[i], 0) & TBSTATE_CHECKED) != 0;
		if (was != open)
			SendMessage(tb, TB_CHECKBUTTON, ids[i], open);
	}
}

// true only when one of our own windows is in front (not Quake or another app)
static bool WndMain_AppInFront()
{
	HWND fg = GetForegroundWindow();
	if (!fg)
		return false;
	DWORD pid = 0;
	GetWindowThreadProcessId(fg, &pid);
	return pid == GetCurrentProcessId();
}

// floating windows mode: panels stay above every view while the app is in front
// (topmost only while active, and not while a modal dialog has the main window disabled)
void WndMain_PanelsTopmost(bool on)
{
	if (!g_bDockReady)
		return;	// still starting up
	on = on && WndMain_ViewsFloating() && !g_bMembersDocked && IsWindowEnabled(g_hwndMain);
	for (int m = 0; m < NUM_MEMBERS; m++)
	{
		HWND h = WndMain_IsPanel(m) ? WndMain_MemberHwnd(m) : NULL;
		if (!h || (GetWindowLong(h, GWL_STYLE) & WS_CHILD))
			continue;
		bool is = (GetWindowLong(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
		if (is != on)
			SetWindowPos(h, on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	}
}

static HWND WndMain_MemberHwnd(int m)
{
	switch (m)
	{
	case M_TEX:		return g_hwndTexFloat;
	case M_LAYERS:	return WndLevel_FloatHwnd();
	case M_SURF:	return g_nLayout == LAYOUT_C ? NULL : g_hwndSurfaceDlg;	// C docks it in the side panel
	}
	Window *w = WndMain_MemberWindow(m);
	return w ? w->wHwnd : NULL;	// not made yet during startup
}

static bool WndMain_MouseInMember(int m)
{
	POINT p;
	GetCursorPos(&p);
	HWND h = WndMain_MemberHwnd(m), under = WindowFromPoint(p);
	return h && under && (under == h || IsChild(h, under));
}

static bool WndMain_MemberOpen(int m)
{
	HWND h = WndMain_MemberHwnd(m);
	return h && IsWindowVisible(h) && !IsIconic(h);
}

// Layers and the Surface Inspector only exist while open
static void WndMain_MemberEnsure(int m)
{
	if (WndMain_MemberHwnd(m))
		return;
	if (m == M_LAYERS)
		WndLevel_ShowFloating();
	else if (m == M_SURF)
		WndSurf_Create();
}

// a pane in main window client pixels, half a gap off each inner edge
static RECT WndMain_PanePixels(int m);

static void WndMain_FrameToChild(HWND h)
{
	ShowWindow(h, SW_HIDE);
	SetWindowLong(h, GWL_STYLE, WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN);
	SetWindowLong(h, GWL_EXSTYLE, WS_EX_CONTROLPARENT);
	SetParent(h, g_hwndMain);
	SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

static void WndMain_FrameToPopup(HWND h)
{
	ShowWindow(h, SW_HIDE);
	SetParent(h, NULL);
	SetWindowLong(h, GWL_STYLE, QE3_FLOAT_STYLE);
	SetWindowLong(h, GWL_EXSTYLE, QE3_FLOAT_EXSTYLE | WS_EX_CONTROLPARENT);
	SetWindowLongPtr(h, GWLP_HWNDPARENT, (LONG_PTR)g_hwndMain);
	SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
	Window::DarkTitleBar(h);
}

// parent: the main window, or the floating panel group
static void WndMain_MemberDock(int m, HWND parent = NULL)
{
	if (!parent)
		parent = g_hwndMain;
	if (WndMain_IsFrame(m))
	{
		HWND h = WndMain_MemberHwnd(m);
		if (!h)
			return;
		if (!(GetWindowLong(h, GWL_STYLE) & WS_CHILD))
		{
			if (m == M_TEX)
			{
				WndMain_TexFloatSave();
				g_bTexFrameDocked = true;
			}
			WndMain_FrameToChild(h);
		}
	}
	else if (m == M_ENT || m == M_OUTLINER)
		WndMain_MemberWindow(m)->Park(parent);	// no border line; moves between hosts itself
	else
		WndMain_MemberWindow(m)->SetFloating(false);
	HWND h = WndMain_MemberHwnd(m);
	if (h && (GetWindowLong(h, GWL_STYLE) & WS_CHILD) && GetParent(h) != parent)
	{	// from the main window to the panel group or back
		ShowWindow(h, SW_HIDE);
		SetParent(h, parent);
	}
}

// spot: visible frame in screen coordinates, or NULL for where it floated last time
static void WndMain_MemberFloat(int m, const RECT *spot, bool show)
{
	if (HWND hr = WndMain_MemberHwnd(m))
		SetWindowRgn(hr, NULL, FALSE);	// left over from builds that rounded docked windows
	if (WndMain_IsFrame(m))
	{
		HWND h = WndMain_MemberHwnd(m);
		if (!h)
			return;
		texFloatPos_t pos;
		if (GetWindowLong(h, GWL_STYLE) & WS_CHILD)
		{
			WndMain_FrameToPopup(h);
			if (m == M_TEX)
			{
				g_bTexFrameDocked = false;
				long size = sizeof(pos);
				if (!spot && Sys_RegistryLoadInfo("TexFloatPos", &pos, &size) && MonitorFromRect(&pos.rc, MONITOR_DEFAULTTONULL))
				{
					MoveWindow(h, pos.rc.left, pos.rc.top, pos.rc.right - pos.rc.left, pos.rc.bottom - pos.rc.top, TRUE);
					spot = NULL;
				}
			}
		}
		if (spot)
			WndMain_FitVisible(h, *spot);
		ShowWindow(h, show ? SW_SHOWNA : SW_HIDE);
		if (m == M_TEX)
			WndMain_TexFloatLayout();
		return;
	}

	Window *w = WndMain_MemberWindow(m);
	if (m == M_ENT || m == M_OUTLINER)
		w->Unpark();
	if (!w->floating)
		w->SetFloating(true, NULL, show);
	else if (show)
		w->Show();
	else
		w->Hide();
	if (spot)
		WndMain_FitVisible(w->wHwnd, *spot);
}

// tile everything into the main window
static RECT WndMain_PanePixels(int m) { return g_paneRect[m]; }

// all panels move in one batch (DeferWindowPos), without Windows copying their old pixels
// (GL views smear when it does), then the gaps and only the panels that moved are redrawn
static void WndMain_ApplyCustom()
{
	g_bMembersDocked = true;
	Group_Sync();
	Tree_Sync();
	Tree_DoLayout();

	struct moved_t { int m; HWND h; bool show; };
	std::vector<moved_t> moved;
	HDWP batch = BeginDeferWindowPos(NUM_MEMBERS);
	for (int m = 0; m < NUM_MEMBERS; m++)
	{
		if (Group_Takes(m))
			continue;	// in the floating panel group: Group_Place
		WndMain_MemberDock(m);
		HWND h = WndMain_MemberHwnd(m);
		if (!h)
			continue;
		if (!g_custom.shown[m] || !g_custom.placed[m] || IsRectEmpty(&g_paneRect[m]))
		{
			if (IsWindowVisible(h))
				ShowWindow(h, SW_HIDE);	// closed, or a tab that isn't showing
			continue;
		}
		RECT r = WndMain_PanePixels(m);
		RECT now;
		GetWindowRect(h, &now);
		MapWindowPoints(NULL, GetParent(h), (POINT*)&now, 2);
		bool vis = IsWindowVisible(h) != FALSE;
		if (vis && EqualRect(&now, &r))
			continue;		// untouched by this change: stays still
		if (batch)
			batch = DeferWindowPos(batch, h, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top,
				SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
		else
			SetWindowPos(h, NULL, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
		moved.push_back({ m, h, !vis });
	}
	if (batch)
		EndDeferWindowPos(batch);

	for (const moved_t &mv : moved)
	{
		if (!mv.show)
			continue;
		if (WndMain_IsFrame(mv.m))
			ShowWindow(mv.h, SW_SHOWNA);
		else
			WndMain_MemberWindow(mv.m)->Show();
	}
	for (const moved_t &mv : moved)
		if (mv.m == M_TEX)
			WndMain_TexFloatLayout();

	if (WndMain_ShellOn())
		RedrawWindow(g_shell->wHwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);	// the gaps first: nothing stale shows in them
	for (const moved_t &mv : moved)
		RedrawWindow(mv.h, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
	if (!WndMain_ShellOn())
		InvalidateRect(g_hwndMain, NULL, FALSE);	// GDI headers
	Group_Place();
}

// out of the tiled layout: toFloat floats everything where it sat, otherwise a
// built-in preset takes over and the panels float where they were last
static void WndMain_LeaveCustom(bool toFloat)
{
	if (!g_bMembersDocked)
		return;
	g_bMembersDocked = false;
	for (int m = 0; m < NUM_MEMBERS; m++)
	{
		bool show = g_custom.shown[m] && g_custom.placed[m];
		RECT r = WndMain_PanePixels(m);
		MapWindowPoints(g_hwndMain, NULL, (POINT*)&r, 2);
		bool here = g_custom.placed[m] && (toFloat || m == M_LAYERS || m == M_SURF);	// those two have no spot of their own
		if (toFloat || WndMain_IsPanel(m))
			WndMain_MemberFloat(m, here && !IsRectEmpty(&r) ? &r : NULL, show);
	}
	if (!toFloat)
	{
		g_bDockZ = g_custom.shown[M_Z] != FALSE;
		g_bDockConsole = g_custom.shown[M_CONSOLE] != FALSE;
	}
}

/*
==================
WndMain_SnapFloating

floating windows snap to each other and to the main window's view area while
moved (sizingEdge 0) or sized (a WMSZ_ edge). r is the outer rectangle
==================
*/
void WndMain_SnapFloating(HWND h, RECT *r, int sizingEdge)
{
	if (!g_bDockReady)
		return;
	RECT wr, vr = WndMain_VisibleRect(h);
	GetWindowRect(h, &wr);
	RECT v = { r->left + (vr.left - wr.left), r->top + (vr.top - wr.top), r->right - (wr.right - vr.right), r->bottom - (wr.bottom - vr.bottom) };

	std::vector<RECT> others;
	RECT a = WndMain_DockAreaFull();
	MapWindowPoints(g_hwndMain, NULL, (POINT*)&a, 2);
	others.push_back(a);
	for (int m = 0; m < NUM_MEMBERS; m++)
	{
		HWND o = WndMain_MemberHwnd(m);
		if (o && o != h && IsWindowVisible(o) && !(GetWindowLong(o, GWL_STYLE) & WS_CHILD))
			others.push_back(WndMain_VisibleRect(o));
	}

	const int tol = 12;
	bool moving = sizingEdge == 0;
	bool L = moving || sizingEdge == WMSZ_LEFT || sizingEdge == WMSZ_TOPLEFT || sizingEdge == WMSZ_BOTTOMLEFT;
	bool R = moving || sizingEdge == WMSZ_RIGHT || sizingEdge == WMSZ_TOPRIGHT || sizingEdge == WMSZ_BOTTOMRIGHT;
	bool T = moving || sizingEdge == WMSZ_TOP || sizingEdge == WMSZ_TOPLEFT || sizingEdge == WMSZ_TOPRIGHT;
	bool B = moving || sizingEdge == WMSZ_BOTTOM || sizingEdge == WMSZ_BOTTOMLEFT || sizingEdge == WMSZ_BOTTOMRIGHT;
	int dxL = tol + 1, dxR = tol + 1, dyT = tol + 1, dyB = tol + 1;
	auto best = [](int &d, int from, int to) { if (abs(to - from) < abs(d)) d = to - from; };
	for (const RECT &o : others)
	{
		if (v.top < o.bottom + tol && v.bottom > o.top - tol)
		{
			// edges in line snap flush; side by side they keep the docked panes' gap
			if (L) { best(dxL, v.left, o.left); best(dxL, v.left, o.right + DOCK_GAP); }
			if (R) { best(dxR, v.right, o.left - DOCK_GAP); best(dxR, v.right, o.right); }
		}
		if (v.left < o.right + tol && v.right > o.left - tol)
		{
			if (T) { best(dyT, v.top, o.top); best(dyT, v.top, o.bottom + DOCK_GAP); }
			if (B) { best(dyB, v.bottom, o.top - DOCK_GAP); best(dyB, v.bottom, o.bottom); }
		}
	}
	if (moving)
	{
		int dx = abs(dxL) <= abs(dxR) ? dxL : dxR;
		int dy = abs(dyT) <= abs(dyB) ? dyT : dyB;
		if (abs(dx) <= tol) OffsetRect(r, dx, 0);
		if (abs(dy) <= tol) OffsetRect(r, 0, dy);
		return;
	}
	if (L && abs(dxL) <= tol) r->left += dxL;
	if (R && abs(dxR) <= tol) r->right += dxR;
	if (T && abs(dyT) <= tol) r->top += dyT;
	if (B && abs(dyB) <= tol) r->bottom += dyB;

	// never smaller than it can be used
	int m = WndMain_MemberOf(h), mw, mh;
	if (m < 0)
		return;
	WndMain_MemberMin(m, mw, mh);
	RECT cr;
	GetClientRect(h, &cr);
	mw += (wr.right - wr.left) - cr.right;	// minimums are for the inside; r is the outer rectangle
	mh += (wr.bottom - wr.top) - cr.bottom;
	if (r->right - r->left < mw)
	{
		if (L && !R) r->left = r->right - mw;
		else r->right = r->left + mw;
	}
	if (r->bottom - r->top < mh)
	{
		if (T && !B) r->top = r->bottom - mh;
		else r->bottom = r->top + mh;
	}
}

/*
==================
WndMain_CaptionMenu

floating windows have no close button: right-click the title bar for Close
==================
*/
bool WndMain_CaptionMenu(HWND h, WPARAM hit, LPARAM lParam)
{
	if (hit == HTCLIENT || hit == HTNOWHERE || hit == HTERROR || hit == HTTRANSPARENT)
		return false;
	HMENU menu = CreatePopupMenu();
	AppendMenuA(menu, MF_STRING, 1, "&Close");
	int cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, (short)LOWORD(lParam), (short)HIWORD(lParam), 0, h, NULL);
	DestroyMenu(menu);
	if (cmd == 1)
		PostMessage(h, WM_CLOSE, 0, 0);
	return true;
}

// smallest a window may get, floating or tiled
#define PANEL_MINW 300	// about the Textures frame's smallest
static void WndMain_MemberMin(int m, int &w, int &h)
{
	switch (m)
	{
	case M_Z:		w = 40; h = 120; break;
	case M_CONSOLE:	w = 160; h = 60; break;
	case M_TEX:		w = PANEL_MINW; h = 160; break;	// the panels share one minimum width
	case M_ENT:		w = PANEL_MINW; h = 460; break;	// keys, angles and spawnflags all visible
	case M_LAYERS:	w = PANEL_MINW; h = 100; break;
	case M_OUTLINER:	w = PANEL_MINW; h = 200; break;
	case M_SURF:	w = PANEL_MINW; h = WndSurf_MinHeight(); break;
	default:		w = 120; h = 100; break;	// views
	}
}

static int WndMain_MemberOf(HWND h)
{
	for (int m = 0; m < NUM_MEMBERS; m++)
		if (h && WndMain_MemberHwnd(m) == h)
			return m;
	return -1;
}

// WM_CONTEXTMENU: Windows turns a right-click on the frame into this rather than WM_NCRBUTTONUP
bool WndMain_FrameContextMenu(HWND h, LPARAM lParam)
{
	if (lParam == -1 || (GetWindowLong(h, GWL_STYLE) & WS_CHILD))
		return false;	// from the keyboard, or tiled
	WPARAM hit = (WPARAM)DefWindowProc(h, WM_NCHITTEST, 0, lParam);
	return WndMain_CaptionMenu(h, hit, lParam);
}

/*
==============================================================================

	SPLIT TREE

	the custom layout is a tree: each node splits its area left|right or
	top/bottom, each leaf is one window. nothing can overlap, and a splitter
	stops where a pane would get smaller than it can be used

==============================================================================
*/

static int Tree_Leaf(int m)
{
	dockNode_t n = { true, false, 0.5f, -1, -1, m, 1, { m } };
	g_tree.push_back(n);
	return (int)g_tree.size() - 1;
}

static int Tree_Split(bool vert, float frac, int a, int b)
{
	if (a < 0) return b;
	if (b < 0) return a;
	dockNode_t n = { false, vert, frac, a, b, -1, 0, {} };
	g_tree.push_back(n);
	return (int)g_tree.size() - 1;
}

// leaf holding m, and its parent
static int Tree_Find(int node, int m, int *parent)
{
	if (node < 0)
		return -1;
	const dockNode_t &n = g_tree[node];
	if (n.leaf)
	{
		for (int i = 0; i < n.ntabs; i++)
			if (n.tabs[i] == m)
				return node;
		return -1;
	}
	int f = Tree_Find(n.a, m, parent);
	if (f < 0)
		f = Tree_Find(n.b, m, parent);
	if (f >= 0 && parent && *parent < 0 && (n.a == f || n.b == f))
		*parent = node;
	return f;
}

static bool Tree_Has(int m) { return Tree_Find(g_root, m, NULL) >= 0; }

// g_custom.shown follows the tree
static void Tree_Sync()
{
	for (int m = 0; m < NUM_MEMBERS; m++)
		g_custom.shown[m] = g_custom.placed[m] = Tree_Has(m);
}

static void Tree_Min(int node, int &w, int &h)
{
	const dockNode_t &n = g_tree[node];
	if (n.leaf)
	{
		w = h = 0;
		for (int i = 0; i < n.ntabs; i++)
		{
			int tw, th;
			WndMain_MemberMin(n.tabs[i], tw, th);
			w = max(w, tw);
			h = max(h, th);
		}
		h += HEADER_H + PANE_TOP + PANE_PAD;
		w += PANE_PAD * 2;
		return;
	}
	int aw, ah, bw, bh;
	Tree_Min(n.a, aw, ah);
	Tree_Min(n.b, bw, bh);
	w = n.vert ? aw + bw + TREE_GAP : max(aw, bw);
	h = n.vert ? max(ah, bh) : ah + bh + TREE_GAP;
}

static int Tree_FirstLeaf(int node)
{
	while (!g_tree[node].leaf)
		node = g_tree[node].a;
	return node;
}

static void Tree_Layout(int node, RECT r)
{
	if (!g_tree[node].leaf)
	{
		// too small for both sides at their minimums: a leaf side becomes tabs of the other
		dockNode_t &s = g_tree[node];
		int aw, ah, bw, bh;
		Tree_Min(s.a, aw, ah);
		Tree_Min(s.b, bw, bh);
		bool tight = s.vert ? aw + bw + TREE_GAP > r.right - r.left : ah + bh + TREE_GAP > r.bottom - r.top;
		if (tight && (g_tree[s.a].leaf || g_tree[s.b].leaf))
		{
			int from = g_tree[s.b].leaf ? s.b : s.a;
			int keep = from == s.b ? s.a : s.b;
			dockNode_t f = g_tree[from];
			g_tree[node] = g_tree[keep];
			int into = Tree_FirstLeaf(node);
			for (int i = 0; i < f.ntabs && g_tree[into].ntabs < NUM_MEMBERS; i++)
				g_tree[into].tabs[g_tree[into].ntabs++] = f.tabs[i];
		}
	}
	dockNode_t n = g_tree[node];
	if (n.leaf)
	{
		g_leaves.push_back({ node, r });
		RECT body = r;
		body.top = min((int)r.bottom, (int)r.top + HEADER_H + PANE_TOP);	// tab strip + border
		body.left = min((int)body.right, (int)body.left + PANE_PAD);	// room for the rounded border
		body.right = max((int)body.left, (int)body.right - PANE_PAD);
		body.bottom = max((int)body.top, (int)body.bottom - PANE_PAD);
		for (int i = 0; i < n.ntabs; i++)
			if (n.tabs[i] == n.member)
				g_paneRect[n.tabs[i]] = body;	// the others stay empty: hidden
		return;
	}
	int aw, ah, bw, bh;
	Tree_Min(n.a, aw, ah);
	Tree_Min(n.b, bw, bh);
	RECT ra = r, rb = r, gap = r;
	if (n.vert)
	{
		int span = r.right - r.left - TREE_GAP;
		int x = r.left + (int)(span * n.frac);
		x = min(x, (int)r.right - TREE_GAP - bw);
		x = max(x, (int)r.left + aw);	// when it can't fit, the first one wins
		ra.right = x;
		rb.left = x + TREE_GAP;
		gap.left = x;
		gap.right = x + TREE_GAP;
	}
	else
	{
		int span = r.bottom - r.top - TREE_GAP;
		int y = r.top + (int)(span * n.frac);
		y = min(y, (int)r.bottom - TREE_GAP - bh);
		y = max(y, (int)r.top + ah);
		ra.bottom = y;
		rb.top = y + TREE_GAP;
		gap.top = y;
		gap.bottom = y + TREE_GAP;
	}
	g_gaps.push_back({ node, gap, r });
	Tree_Layout(n.a, ra);
	Tree_Layout(n.b, rb);
}

static void Tree_DoLayout()
{
	g_gaps.clear();
	g_leaves.clear();
	memset(g_paneRect, 0, sizeof(g_paneRect));
	if (g_root >= 0)
		Tree_Layout(g_root, WndMain_DockAreaFull());
}

// a window opened in the custom layout takes half of the pane under the mouse, else of the biggest
// where each closed window was, to put it back there
struct closedSpot_t { int neighbor; int side; float frac; };	// side 0 tab, 1 left, 2 right, 3 top, 4 bottom
static closedSpot_t g_closed[NUM_MEMBERS] = {
	{ -1 }, { -1 }, { -1 }, { -1 }, { -1 }, { -1 }, { -1 }, { -1 }, { -1 }, { -1 }, { -1 }
};

static int Tree_AnyMember(int node)
{
	const dockNode_t &n = g_tree[node];
	return n.leaf ? n.member : Tree_AnyMember(n.a);
}

// can window m split this leaf's box along vert without either side going under its minimum?
static bool Tree_Fits(int leaf, int m, bool vert)
{
	RECT box = { 0 };
	bool found = false;
	for (const leafBox_t &lb : g_leaves)
		if (lb.node == leaf) { box = lb.r; found = true; }
	if (!found)
		return true;
	int aw, ah, mw, mh;
	Tree_Min(leaf, aw, ah);
	WndMain_MemberMin(m, mw, mh);
	mw += PANE_PAD * 2;
	mh += HEADER_H + PANE_TOP + PANE_PAD;
	int w = box.right - box.left, h = box.bottom - box.top;
	return vert ? aw + mw + TREE_GAP <= w && max(ah, mh) <= h
				: ah + mh + TREE_GAP <= h && max(aw, mw) <= w;
}

static void Tree_AddTab(int leaf, int m)
{
	dockNode_t &n = g_tree[leaf];
	n.tabs[n.ntabs++] = m;
	n.member = m;
}

static void Tree_Insert(int m)
{
	if (Tree_Has(m))
		return;
	if (g_root < 0)
	{
		g_root = Tree_Leaf(m);
		return;
	}
	closedSpot_t c = g_closed[m];
	int at = c.neighbor >= 0 ? Tree_Find(g_root, c.neighbor, NULL) : -1;
	if (at >= 0)
	{
		// back where it was: beside, or a tab of, the window it was next to
		if (c.side == 0 || !Tree_Fits(at, m, c.side == 1 || c.side == 2))
		{
			Tree_AddTab(at, m);	// no room beside it: a tab instead
			return;
		}
		dockNode_t copy = g_tree[at];
		g_tree.push_back(copy);
		int old = (int)g_tree.size() - 1;
		int nl = Tree_Leaf(m);
		dockNode_t &n = g_tree[at];
		bool first = c.side == 1 || c.side == 3;
		n.leaf = false;
		n.vert = c.side == 1 || c.side == 2;
		n.frac = c.frac;
		n.a = first ? nl : old;
		n.b = first ? old : nl;
		n.member = -1;
		n.ntabs = 0;
		return;
	}
	POINT p;
	GetCursorPos(&p);
	ScreenToClient(g_hwndMain, &p);
	int target = -1, best = -1;
	long bestArea = -1;
	for (int o = 0; o < NUM_MEMBERS; o++)
	{
		if (o == m || !Tree_Has(o))
			continue;
		const RECT &r = g_paneRect[o];
		if (PtInRect(&r, p))
			target = o;
		long area = (long)(r.right - r.left) * (r.bottom - r.top);
		if (area > bestArea)
		{
			bestArea = area;
			best = o;
		}
	}
	if (target < 0)
		target = best;
	int leaf = Tree_Find(g_root, target, NULL);
	const RECT &r = g_paneRect[target];
	bool vert = (r.right - r.left) >= (r.bottom - r.top);
	if (!Tree_Fits(leaf, m, vert))
	{
		if (!Tree_Fits(leaf, m, !vert))
		{
			Tree_AddTab(leaf, m);	// too small to split either way
			return;
		}
		vert = !vert;
	}
	dockNode_t copy = g_tree[leaf];	// tabs and all
	g_tree.push_back(copy);
	int oldLeaf = (int)g_tree.size() - 1;
	int newLeaf = Tree_Leaf(m);
	dockNode_t &n = g_tree[leaf];	// the leaf becomes the split
	n.leaf = false;
	n.vert = vert;
	n.frac = 0.5f;
	n.a = oldLeaf;
	n.b = newLeaf;
	n.member = -1;
	n.ntabs = 0;
}

// closing a window: its sibling takes the whole space
static void Tree_Remove(int m)
{
	int parent = -1;
	int leaf = Tree_Find(g_root, m, &parent);
	if (leaf < 0)
		return;
	dockNode_t &l = g_tree[leaf];
	if (l.ntabs > 1)
	{
		g_closed[m] = { l.tabs[0] == m ? l.tabs[1] : l.tabs[0], 0, 0.5f };
		// one of several tabs: just that tab goes
		int k = 0;
		for (int i = 0; i < l.ntabs; i++)
			if (l.tabs[i] != m)
				l.tabs[k++] = l.tabs[i];
		l.ntabs = k;
		if (l.member == m)
			l.member = l.tabs[0];
		return;
	}
	if (parent < 0)
	{
		g_root = -1;
		return;
	}
	const dockNode_t &p = g_tree[parent];
	bool first = p.a == leaf;
	int sib = first ? p.b : p.a;
	g_closed[m] = { Tree_AnyMember(sib), p.vert ? (first ? 1 : 2) : (first ? 3 : 4), p.frac };
	g_tree[parent] = g_tree[sib];
}

// copy of the tree without dead nodes
static int Tree_Compact(int node, std::vector<dockNode_t> &out)
{
	dockNode_t n = g_tree[node];
	if (!n.leaf)
	{
		n.a = Tree_Compact(n.a, out);
		n.b = Tree_Compact(n.b, out);
	}
	out.push_back(n);
	return (int)out.size() - 1;
}

static void Tree_Tidy()
{
	if (g_root < 0)
	{
		g_tree.clear();
		return;
	}
	std::vector<dockNode_t> out;
	g_root = Tree_Compact(g_root, out);
	g_tree.swap(out);
}

static const char *g_szMemberKeys[NUM_MEMBERS] = {
	"camera", "top", "front", "side", "z", "console", "textures", "entity", "layers", "surface", "outliner"
};

// "S v 0.5000 ... ..." or "L camera", prefix order
static void Tree_Write(int node, std::string &s)
{
	if (node < 0)
		return;
	const dockNode_t &n = g_tree[node];
	char buf[64];
	if (n.leaf && n.ntabs > 1)
	{
		sprintf(buf, "T %d %s ", n.ntabs, g_szMemberKeys[n.member]);	// count, showing, then each
		s += buf;
		for (int i = 0; i < n.ntabs; i++)
		{
			s += g_szMemberKeys[n.tabs[i]];
			s += ' ';
		}
		return;
	}
	if (n.leaf)
	{
		sprintf(buf, "L %s ", g_szMemberKeys[n.member]);
		s += buf;
		return;
	}
	sprintf(buf, "S %c %.4f ", n.vert ? 'v' : 'h', n.frac);
	s += buf;
	Tree_Write(n.a, s);
	Tree_Write(n.b, s);
}

static int Tree_Read(const char *&c, int &used, int depth)
{
	char tok[32];
	int len;
	if (depth > 32 || sscanf(c, "%31s%n", tok, &len) != 1)
		return -1;
	c += len;
	if (!strcmp(tok, "L"))
	{
		if (sscanf(c, "%31s%n", tok, &len) != 1)
			return -1;
		c += len;
		for (int m = 0; m < NUM_MEMBERS; m++)
			if (!_stricmp(tok, g_szMemberKeys[m]) && !(used & (1 << m)))
			{
				used |= 1 << m;
				return Tree_Leaf(m);
			}
		return -1;	// unknown or twice
	}
	if (!strcmp(tok, "T"))
	{
		int count;
		char showing[32];
		if (sscanf(c, "%d %31s%n", &count, showing, &len) != 2 || count < 1 || count > NUM_MEMBERS)
			return -1;
		c += len;
		int leaf = -1;
		for (int i = 0; i < count; i++)
		{
			if (sscanf(c, "%31s%n", tok, &len) != 1)
				break;
			c += len;
			for (int m = 0; m < NUM_MEMBERS; m++)
				if (!_stricmp(tok, g_szMemberKeys[m]) && !(used & (1 << m)))
				{
					used |= 1 << m;
					if (leaf < 0)
						leaf = Tree_Leaf(m);
					else
					{
						dockNode_t &l = g_tree[leaf];
						l.tabs[l.ntabs++] = m;
					}
					if (!_stricmp(showing, g_szMemberKeys[m]))
						g_tree[leaf].member = m;
				}
		}
		return leaf;
	}
	if (strcmp(tok, "S"))
		return -1;
	char dir[8];
	float frac;
	if (sscanf(c, "%7s %f%n", dir, &frac, &len) != 2)
		return -1;
	c += len;
	int a = Tree_Read(c, used, depth + 1);
	int b = Tree_Read(c, used, depth + 1);
	return Tree_Split(dir[0] == 'v', max(0.01f, min(0.99f, frac)), a, b);
}

static std::string Tree_ToString()
{
	// no Tree_Tidy here: it renumbers the nodes, and g_leaves/g_gaps (the last layout) would then
	// index past the end of g_tree until the next layout (crash in the shell after Save Layout As).
	// the walk from the root skips dead nodes anyway, so the text is the same
	std::string s;
	Tree_Write(g_root, s);
	return s;
}

static bool Tree_FromString(const char *s)
{
	std::vector<dockNode_t> keep;
	keep.swap(g_tree);
	int used = 0;
	int root = Tree_Read(s, used, 0);
	if (root < 0)
	{
		g_tree.swap(keep);
		return false;
	}
	g_root = root;
	Tree_Tidy();
	Tree_Sync();
	return true;
}

// first split layout: the preset that's up, as a tree
static void Tree_FromPreset()
{
	g_tree.clear();
	RECT a = WndMain_DockAreaFull();
	int *p = g_panes[g_nLayout == LAYOUT_C ? LAYOUT_B : g_nLayout];
	int con = g_bDockConsole ? Tree_Leaf(M_CONSOLE) : -1;
	int root;
	if (g_nLayout == LAYOUT_A)
	{
		const dockSplit_t &d = g_dockA;
		int views = Tree_Split(true, d.main,
			Tree_Split(false, d.topgrid, Tree_Leaf(p[0]), Tree_Leaf(p[2])),
			Tree_Split(false, d.topgrid, Tree_Leaf(p[1]), Tree_Leaf(p[3])));
		root = Tree_Split(false, d.console, views, con);
	}
	else
	{
		const dockSplit_t &d = g_dock;
		int left = Tree_Split(false, d.console, Tree_Leaf(p[0]), con);
		int right = Tree_Split(false, d.topgrid, Tree_Leaf(p[1]),
			Tree_Split(true, d.lowgrids, Tree_Leaf(p[2]), Tree_Leaf(p[3])));
		root = Tree_Split(true, d.main, left, right);
	}
	if (g_bDockZ)
		root = Tree_Split(true, (float)g_nZWidth / max(1, (int)(a.right - a.left)), Tree_Leaf(M_Z), root);
	g_root = root;
	Tree_Tidy();
	Tree_Sync();
}

static int WndMain_CustomDividerAt(POINT p)
{
	for (const splitGap_t &g : g_gaps)
		if (PtInRect(&g.gap, p))
		{
			g_fHitEdge = (float)g.node;
			return g_tree[g.node].vert ? DIV_CUSTOMX : DIV_CUSTOMY;
		}
	return DIV_NONE;
}

static void WndMain_ApplyDock();
static void WndMain_CustomDrag(POINT p)
{
	int node = (int)g_fDragEdge;
	for (const splitGap_t &g : g_gaps)
	{
		if (g.node != node)
			continue;
		dockNode_t &n = g_tree[node];
		int aw, ah, bw, bh;
		Tree_Min(n.a, aw, ah);
		Tree_Min(n.b, bw, bh);
		bool v = n.vert;
		int lo = v ? g.area.left : g.area.top;
		int span = (v ? g.area.right - g.area.left : g.area.bottom - g.area.top) - TREE_GAP;
		if (span <= 0)
			return;
		int at = (v ? p.x : p.y) - lo - TREE_GAP / 2;
		at = max(v ? aw : ah, min(span - (v ? bw : bh), at));
		n.frac = (float)at / span;
		WndMain_ApplyDock();
		return;
	}
}

static const char *WndMain_MemberTitle(int m)
{
	static const char *names[NUM_MEMBERS] = {
		"Camera", "Top (XY)", "Front (XZ)", "Side (YZ)", "Z", "Console", "Textures", "Entity", "Layers", "Surface", "Outliner"
	};
	int grid = m == M_TOP ? 0 : m == M_FRONT ? 2 : m == M_SIDE ? 1 : -1;
	if (grid >= 0)	// Tab may have changed what it shows
	{
		int axis = g_wndGrid[grid]->gv->GetAxis();
		return axis == GRID_YZ ? names[M_SIDE] : axis == GRID_XZ ? names[M_FRONT] : names[M_TOP];
	}
	return names[m];
}

// the X that closes a window: one tab, at the right end of the header; several, at the right end of each tab
static RECT WndMain_CloseRect(const RECT &pane, const RECT &tab, int ntabs)
{
	if (ntabs > 1)
		return { max((int)tab.left, (int)tab.right - CLOSE_W), tab.top, tab.right, tab.bottom };
	return { pane.right - 2 - CLOSE_W, pane.top + 2, pane.right - 2, min((int)pane.bottom, (int)pane.top + HEADER_H) };
}

// where each tab of a leaf's strip sits
static int WndMain_TabRects(HDC dc, const leafBox_t &lb, RECT *out)
{
	const dockNode_t &n = g_tree[lb.node];
	HGDIOBJ old = SelectObject(dc, Theme::UIFont());	// the font the ImGui shell draws the titles in
	int x = lb.r.left + 2;
	for (int i = 0; i < n.ntabs; i++)
	{
		SIZE sz;
		const char *t = WndMain_MemberTitle(n.tabs[i]);
		GetTextExtentPoint32A(dc, t, (int)strlen(t), &sz);
		if (n.ntabs > 1)
		{
			// several: equal widths filling the strip, TAB_SEP apart (the dark strip shows between them)
			int w = (lb.r.right - lb.r.left - 4 - TAB_SEP * (n.ntabs - 1)) / n.ntabs;
			out[i] = { x, lb.r.top + 2, i == n.ntabs - 1 ? (int)lb.r.right - 2 : x + w, lb.r.top + HEADER_H };
		}
		else
			out[i] = { x, lb.r.top + 2, min((int)lb.r.right - 2 - CLOSE_W, x + (int)sz.cx + 18), lb.r.top + HEADER_H };
		x = out[i].right + (n.ntabs > 1 ? TAB_SEP : 2);
	}
	SelectObject(dc, old);
	return n.ntabs;
}

// the tab under p: its window, and the leaf; -1 when not on a strip
static int WndMain_TabAt(POINT p, int *leafNode)
{
	HDC dc = GetDC(g_hwndMain);
	int found = -1;
	for (const leafBox_t &lb : g_leaves)
	{
		RECT strip = lb.r;
		strip.bottom = min((int)strip.bottom, (int)strip.top + HEADER_H);
		if (!PtInRect(&strip, p))
			continue;
		*leafNode = lb.node;
		RECT tabs[NUM_MEMBERS];
		int n = WndMain_TabRects(dc, lb, tabs);
		found = g_tree[lb.node].member;	// the empty part of the strip: the showing one
		for (int i = 0; i < n; i++)
			if (PtInRect(&tabs[i], p))
				found = g_tree[lb.node].tabs[i];
		break;
	}
	ReleaseDC(g_hwndMain, dc);
	return found;
}

// the window whose header X is under p, or -1
static int WndMain_CloseAt(POINT p)
{
	int found = -1;
	HDC dc = GetDC(g_hwndMain);
	for (const leafBox_t &lb : g_leaves)
	{
		if (!PtInRect(&lb.r, p))
			continue;
		RECT tabs[NUM_MEMBERS];
		int n = WndMain_TabRects(dc, lb, tabs);
		for (int i = 0; i < n; i++)
		{
			RECT c = WndMain_CloseRect(lb.r, tabs[i], n);
			if (PtInRect(&c, p))
				found = g_tree[lb.node].tabs[i];
		}
		break;
	}
	ReleaseDC(g_hwndMain, dc);
	return found;
}

#define SHOW_ACTIVE_PANE 0	// off for now: no colored frame on the pane last clicked

// a tab strip on each pane (GDI fallback when the ImGui shell is off)
static void WndMain_PaintCustom(HDC dc)
{
	// no grips: the thin gaps alone, Blender style (the resize cursor shows over them)
	SetBkMode(dc, TRANSPARENT);
	for (const leafBox_t &lb : g_leaves)
	{
		RECT strip = lb.r;
		strip.bottom = min((int)strip.bottom, (int)strip.top + HEADER_H);
		// 1px outline like VS; SHOW_ACTIVE_PANE: an orange frame around the view of the pane last clicked
		Theme::Fill(dc, lb.r, Theme::Panel);
		bool active = g_tree[lb.node].member == g_nActivePane && WndMain_SeveralViews();
		Theme::Frame(dc, lb.r, Theme::Hot);
		// right and bottom a little darker: a slight 3D look
		RECT rightEdge = { lb.r.right - 1, lb.r.top, lb.r.right, lb.r.bottom };
		RECT bottomEdge = { lb.r.left, lb.r.bottom - 1, lb.r.right, lb.r.bottom };
		Theme::Fill(dc, rightEdge, RGB(50, 51, 52));
		Theme::Fill(dc, bottomEdge, RGB(50, 51, 52));
		RECT tabs[NUM_MEMBERS];
		int n = WndMain_TabRects(dc, lb, tabs);
		const dockNode_t &node = g_tree[lb.node];
		HGDIOBJ old = SelectObject(dc, GetStockObject(DEFAULT_GUI_FONT));
		for (int i = 0; i < n; i++)
		{
			bool on = node.tabs[i] == node.member;
			RECT t = tabs[i];
			if (n > 1)
			{
				// flat: the shown tab lighter (pane color), the others dark, covering the outline above and beside them
				if (on)
					Theme::Fill(dc, t, Theme::Panel);
				else
				{
					RECT d = t;
					d.top = lb.r.top;
					if (i == 0)
						d.left = lb.r.left;
					if (i == n - 1)
						d.right = lb.r.right;
					else if (node.tabs[i + 1] != node.member)
						d.right = tabs[i + 1].left;	// no pane-colored gap between two dark tabs
					Theme::Fill(dc, d, Theme::Edge);
					RECT under = { d.left, t.bottom, d.right, t.bottom + 1 };	// thin line under it, on top of the view's border
					Theme::Fill(dc, under, Theme::Hot);
				}
			}
			SetTextColor(dc, on ? Theme::Text : node.tabs[i] == g_nHoverTab ? RGB(170, 170, 170) : RGB(112, 112, 112));
			UINT align = n > 1 ? DT_CENTER : DT_LEFT;
			if (n == 1)
				t.left += 9;
			DrawTextA(dc, WndMain_MemberTitle(node.tabs[i]), -1, &t, DT_SINGLELINE | DT_VCENTER | align | DT_NOPREFIX | DT_END_ELLIPSIS);
		}
		SelectObject(dc, old);
		// no frame around the view inside: flat, Blender style
		if (SHOW_ACTIVE_PANE && active)
		{
			// tight around the view: its sides and bottom are the outline's, its top the header's last row
			RECT view = { lb.r.left + PANE_PAD - 1, min((int)lb.r.bottom, (int)lb.r.top + HEADER_H + PANE_TOP) - 1,
				lb.r.right - PANE_PAD + 1, lb.r.bottom - PANE_PAD + 1 };
			Theme::Frame(dc, view, Theme::Accent);
		}
	}
}

// what the ImGui shell draws: each pane with its header and tabs, and the splitter gaps.
// the same layout WndMain_PaintCustom draws with GDI
bool WndMain_ShellPanes(std::vector<shellPane_t> &panes, std::vector<shellGap_t> &gaps, RECT &area)
{
	panes.clear();
	gaps.clear();
	if (!g_bDockReady || !WndMain_CustomActive())
		return false;
	area = WndMain_DockAreaFull();
	HDC dc = GetDC(g_hwndMain);
	for (const leafBox_t &lb : g_leaves)
	{
		const dockNode_t &n = g_tree[lb.node];
		shellPane_t p = {};
		p.box = lb.r;
		p.header = lb.r;
		p.header.bottom = min((int)lb.r.bottom, (int)lb.r.top + HEADER_H);
		p.active = n.member == g_nActivePane && WndMain_SeveralViews();
		p.panel = WndMain_IsPanel(n.member);
		p.view = { lb.r.left + PANE_PAD, lb.r.top + HEADER_H + PANE_TOP, lb.r.right - PANE_PAD, lb.r.bottom - PANE_PAD };
		RECT tabs[NUM_MEMBERS];
		int k = WndMain_TabRects(dc, lb, tabs);
		for (int i = 0; i < k && i < 12; i++)
			p.tabs[p.ntabs++] = { WndMain_MemberTitle(n.tabs[i]), n.tabs[i] == n.member, tabs[i], WndMain_CloseRect(lb.r, tabs[i], k) };
		panes.push_back(p);
	}
	ReleaseDC(g_hwndMain, dc);
	for (const splitGap_t &g : g_gaps)
		gaps.push_back({ g.gap, g_tree[g.node].vert,
			(g_nDragDivider == DIV_CUSTOMX || g_nDragDivider == DIV_CUSTOMY) && (int)g_fDragEdge == g.node });
	return true;
}

// the shell covers the dock area under the panels while the tiled layout is on
static void WndMain_PlaceShell()
{
	if (!g_shell || !g_shell->wHwnd)
		return;
	bool editing = g_shell->Editing();	// the Style Editor covers the dock area in any layout
	if (!WndMain_CustomActive() && !editing)
	{
		if (IsWindowVisible(g_shell->wHwnd))
			ShowWindow(g_shell->wHwnd, SW_HIDE);
		return;
	}
	RECT a = WndMain_DockAreaFull();
	SetWindowPos(g_shell->wHwnd, editing ? HWND_TOP : HWND_BOTTOM, a.left, a.top, a.right - a.left, a.bottom - a.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
	g_shell->Redraw();
}

void WndMain_ToolbarMoved()
{
	WndMain_PackRebar();
	WndMain_ApplyDock();
	RedrawWindow(g_hwndMain, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN);
	RedrawWindow(g_hwndRebar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);	// now: Preferences may still have textures to load
}

// Window > ImGui Style Editor: open or close it
void WndMain_ToggleStyleEditor()
{
	if (!g_shell || !g_shell->wHwnd)
		return;
	g_shell->SetEditing(!g_shell->Editing());
	WndMain_PlaceShell();
	if (!g_shell->Editing())
		RedrawWindow(g_hwndMain, NULL, NULL, RDW_INVALIDATE | RDW_ALLCHILDREN);	// the panels it covered
}

/*
==================
tab dragging

drag a pane's tab onto another pane: its middle adds it as a tab, its sides
split it. near the main window's edges it docks along the whole side
==================
*/
static int	g_nTabDrag = -1;		// the window being dragged
static bool	g_bTabDragging;
static POINT g_ptTabDown;
static HWND	g_hwndDropHint;
struct dropTarget_t { int member; int side; };	// member -1: the whole area. side 0 middle, 1 left, 2 right, 3 top, 4 bottom

static dropTarget_t WndMain_DropAt(POINT p, RECT *hint)
{
	dropTarget_t none = { -1, -1 };
	RECT a = WndMain_DockAreaFull();
	if (!PtInRect(&a, p))
		return none;
	const int edge = 24;
	int w = a.right - a.left, h = a.bottom - a.top;
	if (p.x < a.left + edge) { *hint = { a.left, a.top, a.left + w / 4, a.bottom }; return { -1, 1 }; }
	if (p.x >= a.right - edge) { *hint = { a.right - w / 4, a.top, a.right, a.bottom }; return { -1, 2 }; }
	if (p.y < a.top + edge) { *hint = { a.left, a.top, a.right, a.top + h / 4 }; return { -1, 3 }; }
	if (p.y >= a.bottom - edge) { *hint = { a.left, a.bottom - h / 4, a.right, a.bottom }; return { -1, 4 }; }
	for (const leafBox_t &lb : g_leaves)
	{
		if (!PtInRect(&lb.r, p))
			continue;
		const dockNode_t &n = g_tree[lb.node];
		bool mine = false;
		for (int i = 0; i < n.ntabs; i++)
			mine |= n.tabs[i] == g_nTabDrag;
		if (mine && n.ntabs == 1)
			return none;	// onto itself
		RECT r = lb.r;
		float fx = (float)(p.x - r.left) / max(1, (int)(r.right - r.left));
		float fy = (float)(p.y - r.top) / max(1, (int)(r.bottom - r.top));
		int side = 0;
		if (fx < 0.3f || fx > 0.7f || fy < 0.3f || fy > 0.7f)
		{
			float d[4] = { fx, 1 - fx, fy, 1 - fy };
			int k = 0;
			for (int i = 1; i < 4; i++)
				if (d[i] < d[k])
					k = i;
			side = k + 1;
		}
		if (side == 0 && mine)
			return none;	// already one of its tabs
		*hint = r;
		if (side == 1) hint->right = (r.left + r.right) / 2;
		if (side == 2) hint->left = (r.left + r.right) / 2;
		if (side == 3) hint->bottom = (r.top + r.bottom) / 2;
		if (side == 4) hint->top = (r.top + r.bottom) / 2;
		return { n.member == g_nTabDrag ? n.tabs[n.tabs[0] == g_nTabDrag ? 1 : 0] : n.member, side };
	}
	return none;
}

static void WndMain_ShowDropHint(const RECT *r)
{
	if (!r)
	{
		if (g_hwndDropHint)
			ShowWindow(g_hwndDropHint, SW_HIDE);
		return;
	}
	if (!g_hwndDropHint)
	{
		WNDCLASSA wc = {};
		wc.lpfnWndProc = DefWindowProcA;
		wc.hInstance = g_qeglobals.d_hInstance;
		wc.hbrBackground = CreateSolidBrush(Theme::Accent);
		wc.lpszClassName = "eqdDropHint";
		RegisterClassA(&wc);
		g_hwndDropHint = CreateWindowExA(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
			"eqdDropHint", "", WS_POPUP, 0, 0, 10, 10, g_hwndMain, NULL, g_qeglobals.d_hInstance, NULL);
		SetLayeredWindowAttributes(g_hwndDropHint, 0, 70, LWA_ALPHA);
	}
	RECT s = *r;
	MapWindowPoints(g_hwndMain, NULL, (POINT*)&s, 2);
	SetWindowPos(g_hwndDropHint, HWND_TOPMOST, s.left, s.top, s.right - s.left, s.bottom - s.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
}

static void WndMain_DoDrop(int m, dropTarget_t t)
{
	Tree_Remove(m);
	if (g_root < 0)
		g_root = Tree_Leaf(m);
	else if (t.member < 0)
	{
		bool vert = t.side == 1 || t.side == 2, first = t.side == 1 || t.side == 3;
		int nl = Tree_Leaf(m);
		g_root = first ? Tree_Split(vert, 0.25f, nl, g_root) : Tree_Split(vert, 0.75f, g_root, nl);
	}
	else
	{
		int leaf = Tree_Find(g_root, t.member, NULL);
		if (leaf < 0)
			Tree_Insert(m);
		else if (t.side == 0)
		{
			dockNode_t &n = g_tree[leaf];
			n.tabs[n.ntabs++] = m;
			n.member = m;
		}
		else
		{
			dockNode_t copy = g_tree[leaf];
			g_tree.push_back(copy);
			int old = (int)g_tree.size() - 1;
			int nl = Tree_Leaf(m);
			dockNode_t &n = g_tree[leaf];
			bool first = t.side == 1 || t.side == 3;
			n.leaf = false;
			n.vert = t.side == 1 || t.side == 2;
			n.frac = 0.5f;
			n.a = first ? nl : old;
			n.b = first ? old : nl;
			n.member = -1;
			n.ntabs = 0;
		}
	}
	Tree_Tidy();
	Tree_Sync();
	WndMain_ApplyDock();
}

// main window mouse, split panes only: true if it was for a tab strip
static bool WndMain_TabMouse(UINT msg, POINT p)
{
	if (!WndMain_CustomActive())
		return false;
	int leaf = -1;
	switch (msg)
	{
	case WM_LBUTTONDOWN:
	{
		int c = WndMain_CloseAt(p);
		if (c >= 0)
		{	// the header's X
			WndMain_CustomShow(c, false);
			return true;
		}
		int m = WndMain_TabAt(p, &leaf);
		if (m < 0)
			return false;
		if (g_tree[leaf].member != m)
		{
			g_tree[leaf].member = m;	// show that tab
			WndMain_ApplyDock();
			if (m == M_TEX)
				g_wndTexture->texv->Refresh();
		}
		g_nTabDrag = m;
		g_bTabDragging = false;
		g_ptTabDown = p;
		SetCapture(g_hwndMain);
		return true;
	}
	case WM_MOUSEMOVE:
	{
		if (g_nTabDrag < 0)
			return false;
		if (!g_bTabDragging && abs(p.x - g_ptTabDown.x) + abs(p.y - g_ptTabDown.y) < 6)
			return true;
		g_bTabDragging = true;
		RECT hint;
		dropTarget_t t = WndMain_DropAt(p, &hint);
		WndMain_ShowDropHint(t.side >= 0 ? &hint : NULL);
		SetCursor(LoadCursor(NULL, t.side >= 0 ? IDC_SIZEALL : IDC_NO));
		return true;
	}
	case WM_LBUTTONUP:
	{
		if (g_nTabDrag < 0)
			return false;
		int m = g_nTabDrag;
		bool dragging = g_bTabDragging;
		g_nTabDrag = -1;
		ReleaseCapture();
		WndMain_ShowDropHint(NULL);
		RECT hint;
		dropTarget_t t = WndMain_DropAt(p, &hint);
		if (dragging && t.side >= 0)
			WndMain_DoDrop(m, t);
		return true;
	}
	case WM_RBUTTONUP:
	{
		int m = WndMain_TabAt(p, &leaf);
		if (m < 0)
			return false;
		HMENU menu = CreatePopupMenu();
		AppendMenuA(menu, MF_STRING, 1, "&Close");
		POINT s = p;
		ClientToScreen(g_hwndMain, &s);
		if (TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, s.x, s.y, 0, g_hwndMain, NULL) == 1)
			WndMain_CustomShow(m, false);
		DestroyMenu(menu);
		return true;
	}
	}
	return false;
}

// an unselected tab's text brightens while the mouse is over it
static void WndMain_TabHover(POINT *p)
{
	int m = -1, leaf = -1;
	if (WndMain_ShellOn())
		return;	// the shell lights the tab under the mouse itself
	if (p && WndMain_CustomActive())
		m = WndMain_TabAt(*p, &leaf);
	if (m == g_nHoverTab)
		return;
	g_nHoverTab = m;
	InvalidateRect(g_hwndMain, NULL, FALSE);
	if (m >= 0)
	{
		TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, g_hwndMain, 0 };
		TrackMouseEvent(&tme);	// WM_MOUSELEAVE clears it
	}
}

static void WndMain_UpdateFloatButton()
{
	if (!g_hwndToolbar[10])
		return;
	SendMessage(g_hwndToolbar[10], TB_CHECKBUTTON, (WPARAM)ID_WINDOW_FLOATVIEWS, WndMain_ViewsFloating() ? TRUE : FALSE);
	SendMessage(g_hwndToolbar[10], TB_ENABLEBUTTON, (WPARAM)ID_WINDOW_FLOATVIEWS, g_nLayout != LAYOUT_C ? TRUE : FALSE);
}

static void WndMain_ApplyDock()
{
	if (!g_bDockReady || IsIconic(g_hwndMain))
		return;

	WndMain_PlaceShell();
	if (WndMain_CustomActive())
	{
		WndMain_ParkInspectors(false);
		WndMain_TexFloatAdopt();
		WndMain_ApplyCustom();
		WndMain_UpdateFloatButton();
		return;
	}
	WndMain_LeaveCustom(false);
	Group_Place();	// hides the panel group

	RECT a = WndMain_DockArea();

	WndMain_ParkInspectors(g_nLayout == LAYOUT_C);
	if (g_nLayout != LAYOUT_C)
		WndMain_TexFloatAdopt();	// at startup ParkInspectors(false) does nothing

	bool fl = WndMain_ViewsFloating();
	for (int v = 0; v < NUM_VIEWS; v++)
	{
		Window *w = WndMain_ViewWindow(v);
		bool was = w->floating;
		w->SetFloating(fl);
		if (fl && !was && g_bStartupShown && !g_savedShown[v])
			w->Hide();	// closed last session
	}

	// Z and console float too; a closed one stays closed until toggled
	Window *extra[2] = { g_wndZ, g_wndConsole };
	bool *shown[2] = { &g_bDockZ, &g_bDockConsole };
	for (int i = 0; i < 2; i++)
	{
		bool was = extra[i]->floating;
		if (was && !fl)
			*shown[i] = extra[i]->IsOpen();	// closed with its X while floating
		extra[i]->SetFloating(fl);
		if (fl && !was && !*shown[i])
			extra[i]->Hide();
	}

	// Z column on the left, full height, like the console along the bottom
	RECT full = WndMain_DockAreaFull();
	if (fl)
		;
	else if (g_bDockZ)
		WndMain_DockPanel(g_wndZ, full.left, full.top, min((int)full.right, (int)full.left + g_nZWidth), full.bottom);
	else
		g_wndZ->Hide();
	WndMain_UpdateFloatButton();

	if (fl)
	{
		// everything has its own frame
		InvalidateRect(g_hwndMain, NULL, TRUE);
		UpdateWindow(g_hwndMain);
		return;
	}

	if (g_nLayout == LAYOUT_C)
	{
		int x = DockLerp(a.left, a.right, g_dockC.main);
		int con = DockLerp(a.top, a.bottom, g_dockC.console);
		int g = DOCK_GAP / 2, g2 = DOCK_GAP - g;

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
WndMain_ViewTrade

custom and floating layouts: view window 'to' takes the place of 'from'. when both
are up they swap places; otherwise 'from' closes. axis >= 0 sets a 2D view's axis
==================
*/
static int	g_nCamStandIn = -1;	// the 2D view that took the 3D view's place on Tab: past its last axis 3D comes back

static void WndMain_ViewTrade(int from, int to, int axis)
{
	if (to >= M_TOP && to <= M_SIDE && axis >= 0)
		g_wndGrid[to == M_TOP ? 0 : to == M_FRONT ? 2 : 1]->SetAxis(axis);	// members top, front, side are grids 0, 2, 1
	if (WndMain_CustomActive())
	{
		int la = Tree_Find(g_root, from, NULL), lb = Tree_Find(g_root, to, NULL);
		if (la < 0)
			return;
		for (int i = 0; i < g_tree[la].ntabs; i++)
			if (g_tree[la].tabs[i] == from)
				g_tree[la].tabs[i] = to;
		if (g_tree[la].member == from)
			g_tree[la].member = to;
		if (lb >= 0 && lb != la)
		{
			for (int i = 0; i < g_tree[lb].ntabs; i++)
				if (g_tree[lb].tabs[i] == to)
					g_tree[lb].tabs[i] = from;
			if (g_tree[lb].member == to)
				g_tree[lb].member = from;
		}
		WndMain_ApplyDock();
	}
	else
	{
		HWND hf = WndMain_MemberHwnd(from), ht = WndMain_MemberHwnd(to);
		if (!hf)
			return;
		RECT rf = WndMain_VisibleRect(hf);
		bool bothUp = ht && IsWindowVisible(ht);
		RECT rt = bothUp ? WndMain_VisibleRect(ht) : rf;
		WndMain_MemberFloat(to, &rf, true);
		if (bothUp)
			WndMain_MemberFloat(from, &rt, true);
		else
			ShowWindow(hf, SW_HIDE);
	}
	g_nCamStandIn = (from == M_CAM) ? to : (to == M_CAM ? -1 : g_nCamStandIn);
	g_nActivePane = to;
	InvalidateRect(g_hwndMain, NULL, FALSE);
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

	if (WndMain_CustomActive() || WndMain_ViewsFloating())
	{
		// just the view under the mouse moves on to the next axis; two can show the same one
		int m = WndMain_MemberOf(under);
		if (m == M_CAM)
		{
			// 3D -> a 2D view not already up, top first; then its axes, then back to 3D
			for (int g = M_TOP; g <= M_SIDE; g++)
			{
				HWND h = WndMain_MemberHwnd(g);
				bool up = WndMain_CustomActive() ? Tree_Has(g) : (h && IsWindowVisible(h));
				if (!up)
				{
					WndMain_ViewTrade(M_CAM, g, GRID_XY);
					break;
				}
			}
			return;
		}
		for (int i = 0; i < 3; i++)
			if (g_wndGrid[i]->wHwnd == under)
			{
				int gm = i == 0 ? M_TOP : i == 2 ? M_FRONT : M_SIDE;
				if (gm == g_nCamStandIn && g_wndGrid[i]->gv->GetAxis() == GRID_XZ)
					WndMain_ViewTrade(gm, M_CAM, -1);	// been through top, side, front (XY, YZ, XZ): 3D again
				else
				{
					g_wndGrid[i]->CycleAxis();
					WndMain_UpdateWindows(W_XY);
				}
				RedrawWindow(under, NULL, NULL, RDW_FRAME | RDW_INVALIDATE);	// floating header title
				InvalidateRect(g_hwndMain, NULL, FALSE);	// docked tab title
			}
		return;
	}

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

viewport C, or a custom layout that has that panel docked as a tab
==================
*/
void WndMain_ShowSideTab(int tab, bool focus)
{
	if (WndMain_CustomActive())
	{
		int m = tab == SIDE_ENTITIES ? M_ENT : tab == SIDE_SURFACES ? M_SURF : M_TEX;
		int leaf = Tree_Find(g_root, m, NULL);
		if (leaf < 0)
			return;		// not docked in this layout
		if (g_tree[leaf].member != m)
		{
			g_tree[leaf].member = m;	// bring that tab forward
			WndMain_ApplyDock();
			if (m == M_TEX)
				g_wndTexture->texv->Refresh();
		}
		if (focus)
		{
			if (m == M_ENT)
				g_wndEntity->Focus();
			else if (m == M_SURF && g_hwndSurfaceDlg)
				SetFocus(g_hwndSurfaceDlg);
		}
		return;
	}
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

only an entity selection switches the panel (to Entities). faces and plain
brushes leave the tab where it is, so texturing many walls never jumps around
==================
*/
void WndMain_SelectionChanged()
{
	static bool last = false;
	bool ent = false;

	if (!Selection::NumFaces() && Selection::HasBrushes())
		for (Brush *b = g_brSelectedBrushes.Next(); b != &g_brSelectedBrushes; b = b->Next())
			if (!b->owner->IsWorld())
			{
				ent = true;	// any entity in the selection wins
				break;
			}

	if (ent && !last)
	{
		// picked in the Outliner: an Entity tab sharing its pane doesn't cover it
		const bool shared = WndMain_CustomActive() && Tree_Has(M_ENT) && Tree_Has(M_OUTLINER)
			&& Tree_Find(g_root, M_ENT, NULL) == Tree_Find(g_root, M_OUTLINER, NULL);
		if (!shared || !WndMain_MouseInMember(M_OUTLINER))
			WndMain_ShowSideTab(SIDE_ENTITIES, false);
		Group_SelectTab(M_ENT);	// the floating panel group follows the same rule
	}
	last = ent;
}

/*
==================
WndMain_SwapGridCam
==================
*/
void WndMain_SwapGridCam()
{
	if (WndMain_CustomActive() || WndMain_ViewsFloating())
	{
		// Shift+Tab over the 3D view (or the top view standing in for it): 3D <-> top
		POINT p;
		GetCursorPos(&p);
		int m = WndMain_MemberOf(WndMain_WindowForPoint(p));
		if (m == M_CAM)
			WndMain_ViewTrade(M_CAM, M_TOP, GRID_XY);
		else if (m == M_TOP)
			WndMain_ViewTrade(M_TOP, M_CAM, -1);
		return;
	}
	WndMain_SwapPanes(WndMain_PaneShowing(VIEW_PERSPECTIVE), WndMain_PaneShowing(VIEW_TOP));
}

static int WndMain_DividerAt(POINT p)
{
	if (!g_bDockReady)
		return DIV_NONE;
	if (WndMain_CustomActive())
		return WndMain_CustomDividerAt(p);

	if (g_bDockZ && !WndMain_ViewsFloating())
	{
		RECT full = WndMain_DockAreaFull();
		if (p.y >= full.top && p.y < full.bottom && abs(p.x - WndMain_ZDividerX()) <= DOCK_GAP / 2)
			return DIV_ZCOL;
	}

	RECT a = WndMain_DockArea();
	if (!PtInRect(&a, p))
		return DIV_NONE;

	if (WndMain_ViewsFloating())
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
	if (g_nDragDivider == DIV_CUSTOMX || g_nDragDivider == DIV_CUSTOMY)
	{
		WndMain_CustomDrag(p);
		return;
	}
	if (g_nDragDivider == DIV_ZCOL)
	{
		RECT full = WndMain_DockAreaFull();
		g_nZWidth = max(ZCOL_MIN, min((int)(full.right - full.left) / 3, (int)(p.x - full.left - DOCK_GAP / 2)));
		WndMain_ApplyDock();
		return;
	}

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
	if (WndMain_CustomActive())
	{
		WndMain_CustomShow(M_CONSOLE, !g_custom.shown[M_CONSOLE]);
		return;
	}
	if (WndMain_ViewsFloating())
	{
		g_bDockConsole = !g_wndConsole->IsOpen();
		if (g_bDockConsole)
		{
			g_wndConsole->Show();
			g_wndConsole->ScrollToEnd();
		}
		else
			g_wndConsole->Hide();
		return;
	}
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
bool WndMain_ConsoleShown() { return WndMain_CustomActive() ? g_custom.shown[M_CONSOLE] != FALSE : WndMain_ViewsFloating() ? g_wndConsole->IsOpen() : g_bDockConsole; }

/*
==============
WndMain_ToggleZ

the Z view docks down the left side in every layout
=============
*/
void WndMain_ToggleZ()
{
	if (WndMain_CustomActive())
	{
		WndMain_CustomShow(M_Z, !g_custom.shown[M_Z]);
		return;
	}
	if (WndMain_ViewsFloating())
	{
		g_bDockZ = !g_wndZ->IsOpen();
		if (g_bDockZ)
			g_wndZ->Show();
		else
			g_wndZ->Hide();
		return;
	}
	g_bDockZ = !g_bDockZ;
	WndMain_ApplyDock();
}

bool WndMain_ZShown() { return WndMain_CustomActive() ? g_custom.shown[M_Z] != FALSE : WndMain_ViewsFloating() ? g_wndZ->IsOpen() : g_bDockZ; }

// floating windows mode was removed in 3.3.b3: everything stays docked

/*
==============
WndMain_SplitLayout

Window > Presets > Split Panes: the custom tree, started from the preset that's up
=============
*/
void WndMain_SplitLayout()
{
	g_szCurPreset[0] = 0;
	if (WndMain_CustomActive())
		return;
	bool wasSplit = g_bFloatViews && g_bCustomDock && g_root >= 0;	// floated out of split panes: back to them
	WndMain_PanelsTopmost(false);
	g_bFloatViews = false;
	if (!wasSplit)
		Tree_FromPreset();
	if (g_nLayout == LAYOUT_C)
		g_nLayout = LAYOUT_A;	// the inspectors become panes
	g_bCustomDock = true;
	WndMain_ApplyDock();
}

bool WndMain_FloatViewsOn() { return WndMain_ViewsFloating(); }

/*
==============================================================================

	FLOATING PANEL GROUP

	Preferences > Docked panels off: Entity, Surface, Textures, Layers and Outliner leave
	the tiled layout and sit as tabs of one floating window, like Radiant's
	group dialog. opening any of them opens the whole window on that tab, and
	closing the tab that shows closes the window

==============================================================================
*/
static HWND	g_hwndGroup;
static bool	g_groupShown;
static int	g_groupActive = M_ENT;
static bool	g_groupWas;		// the panels went into the group: they go back when Docked panels comes on
static bool	g_groupLoaded;
static std::vector<int> g_groupTaken;	// the order they left the tiled layout, put back in reverse
static int	g_groupHot = -1;	// tab under the mouse, or GROUP_HOT_X
static const int g_groupTabs[] = { M_ENT, M_SURF, M_TEX, M_LAYERS, M_OUTLINER };
#define GROUP_NTABS 5
#define GROUP_HOT_X 100
#define GROUP_EDGE 6	// grab width for sizing, inside the window
#define GROUP_HEAD GROUP_BORDER	// the Windows caption is the header (dark, like the other popups): a gap above the tabs
#define GROUP_BORDER 5	// the panel-colored border around the tabs and the panel
struct groupState_t { RECT rc; int shown; int active; };

static bool Group_On() { return !g_cfgUI.PanelsDocked && WndMain_CustomActive(); }
static bool Group_Takes(int m) { return Group_On() && WndMain_IsPanel(m); }

// on top a header like the other floating windows' (title, X closing the window), the tabs under it
static RECT Group_CloseRect()
{
	RECT c;
	GetClientRect(g_hwndGroup, &c);
	(void)c;
	return { 0, 0, 0, 0 };	// the caption's own X closes it
}

static void Group_TabRects(RECT *out)
{
	RECT c;
	GetClientRect(g_hwndGroup, &c);
	const int inset = GROUP_BORDER + 6, sep = 8;	// buttons a bit narrower than the panel, spaced apart
	int x = inset;
	int w = (c.right - 2 * inset - sep * (GROUP_NTABS - 1)) / GROUP_NTABS;
	for (int i = 0; i < GROUP_NTABS; i++)
	{
		out[i] = { x, GROUP_HEAD, i == GROUP_NTABS - 1 ? (int)c.right - inset : x + w, GROUP_HEAD + HEADER_H };
		x = out[i].right + sep;
	}
}

static RECT Group_Body()
{
	RECT c;
	GetClientRect(g_hwndGroup, &c);
	c.top = min((int)c.bottom, GROUP_HEAD + HEADER_H + GROUP_BORDER);	// a gap under the tab buttons
	c.left = min((int)c.right, (int)c.left + GROUP_BORDER);
	c.right = max((int)c.left, (int)c.right - GROUP_BORDER);
	c.bottom = max((int)c.top, (int)c.bottom - GROUP_BORDER);
	return c;
}

// tab index, GROUP_HOT_X, or -1. p in client pixels
static int Group_HitTab(POINT p)
{
	RECT x = Group_CloseRect();
	if (PtInRect(&x, p))
		return GROUP_HOT_X;
	RECT tabs[GROUP_NTABS];
	Group_TabRects(tabs);
	for (int i = 0; i < GROUP_NTABS; i++)
		if (PtInRect(&tabs[i], p))
			return i;
	return -1;
}

static void Group_Load()
{
	if (g_groupLoaded)
		return;
	g_groupLoaded = true;
	groupState_t s;
	long size = sizeof(s);
	if (Sys_RegistryLoadInfo("PanelGroup", &s, &size) && size == sizeof(s))
	{
		g_groupShown = s.shown != 0;
		if (WndMain_IsPanel(s.active))
			g_groupActive = s.active;
	}
}

static void Group_Save()
{
	groupState_t s = {};
	long size = sizeof(s);
	if (!Sys_RegistryLoadInfo("PanelGroup", &s, &size) || size != sizeof(s))
		s = {};
	if (g_hwndGroup)
	{
		WINDOWPLACEMENT wp = { sizeof(wp) };
		GetWindowPlacement(g_hwndGroup, &wp);
		s.rc = wp.rcNormalPosition;
	}
	if (g_groupLoaded)
	{
		s.shown = g_groupShown;
		s.active = g_groupActive;
	}
	Sys_RegistrySaveInfo("PanelGroup", &s, sizeof(s));
}

// a tab drawn as a rounded button
static void Group_TabFill(HDC dc, RECT r, COLORREF c)
{
	if (r.right <= r.left || r.bottom <= r.top)
		return;
	Theme::RoundFill(dc, r, Theme::Rounding, c, Theme::Panel);	// smooth corners, like the fields and buttons
}

static void Group_Paint(HDC out)
{
	RECT c;
	GetClientRect(g_hwndGroup, &c);
	HDC dc = CreateCompatibleDC(out);
	HBITMAP bm = CreateCompatibleBitmap(out, max(1, (int)c.right), max(1, (int)c.bottom));
	HGDIOBJ oldBm = SelectObject(dc, bm);

	// all panel color, a wide border around the tabs and the panel
	Theme::Fill(dc, c, Theme::Panel);

	const COLORREF tabHot = RGB((GetRValue(Theme::Edge) + GetRValue(Theme::Panel)) / 2, (GetGValue(Theme::Edge) + GetGValue(Theme::Panel)) / 2,
		(GetBValue(Theme::Edge) + GetBValue(Theme::Panel)) / 2);
	RECT tabs[GROUP_NTABS];
	Group_TabRects(tabs);
	SetBkMode(dc, TRANSPARENT);
	HGDIOBJ oldFont = SelectObject(dc, Theme::UIFont());
	for (int i = 0; i < GROUP_NTABS; i++)
	{
		const int m = g_groupTabs[i];
		const bool on = m == g_groupActive, hot = !on && g_groupHot == i;
		RECT t = tabs[i];
		Group_TabFill(dc, t, on ? RGB(104, 106, 108) : hot ? tabHot : Theme::Edge);
		SetTextColor(dc, on ? Theme::Text : hot ? RGB(170, 170, 170) : RGB(128, 128, 128));
		DrawTextA(dc, WndMain_MemberTitle(m), -1, &t, DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
	}
	SelectObject(dc, oldFont);

	BitBlt(out, 0, 0, c.right, c.bottom, dc, 0, 0, SRCCOPY);
	SelectObject(dc, oldBm);
	DeleteObject(bm);
	DeleteDC(dc);
}

static void Group_Place();

static LRESULT CALLBACK Group_Proc(HWND wnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
	switch (msg)
	{
	case WM_ERASEBKGND:
		return 1;
	case WM_PAINT:
	{
		PAINTSTRUCT ps;
		HDC dc = BeginPaint(wnd, &ps);
		Group_Paint(dc);
		EndPaint(wnd, &ps);
		return 0;
	}
	case WM_MOUSEMOVE:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		int hot = Group_HitTab(p);
		if (hot != g_groupHot)
		{
			g_groupHot = hot;
			InvalidateRect(wnd, NULL, FALSE);
			TRACKMOUSEEVENT tm = { sizeof(tm), TME_LEAVE, wnd, 0 };
			TrackMouseEvent(&tm);
		}
		return 0;
	}
	case WM_MOUSELEAVE:
		if (g_groupHot != -1)
		{
			g_groupHot = -1;
			InvalidateRect(wnd, NULL, FALSE);
		}
		return 0;
	case WM_LBUTTONDOWN:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		int hit = Group_HitTab(p);
		if (hit == GROUP_HOT_X)
		{
			PostMessage(wnd, WM_CLOSE, 0, 0);
			return 0;
		}
		if (hit >= 0)
		{
			int m = g_groupTabs[hit];
			if (m != g_groupActive)
			{
				g_groupActive = m;
				Group_Place();
			}
		}
		return 0;
	}
	case WM_CLOSE:
		g_groupShown = false;
		Group_Place();
		WndMain_UpdatePanelButtons();
		return 0;
	case WM_SIZE:
		if (IsWindowVisible(wnd))
			Group_Place();
		InvalidateRect(wnd, NULL, FALSE);
		return 0;
	case WM_MOVING:
	case WM_SIZING:
		WndMain_SnapFloating(wnd, (RECT*)lParam, msg == WM_SIZING ? (int)wParam : 0);
		return TRUE;
	case WM_ACTIVATE:
		InvalidateRect(wnd, NULL, FALSE);	// the title brightens while active
		break;
	case WM_EXITSIZEMOVE:
		Group_Save();
		return 0;
	case WM_SETFOCUS:
		if (HWND h = WndMain_MemberHwnd(g_groupActive))
			if (GetParent(h) == wnd && IsWindowVisible(h))
				SetFocus(h);
		return 0;
	}
	return DefWindowProc(wnd, msg, wParam, lParam);
}

static void Group_Create()
{
	if (g_hwndGroup)
		return;
	WNDCLASSA wc = {};
	wc.lpfnWndProc = Group_Proc;
	wc.hInstance = g_qeglobals.d_hInstance;
	wc.hCursor = LoadCursor(NULL, IDC_ARROW);
	wc.lpszClassName = "eqdPanelGroup";
	RegisterClassA(&wc);

	// where it was last time, else along the main window's right side
	groupState_t s;
	long size = sizeof(s);
	RECT rc;
	if (Sys_RegistryLoadInfo("PanelGroup", &s, &size) && size == sizeof(s) && s.rc.right - s.rc.left > 100
		&& MonitorFromRect(&s.rc, MONITOR_DEFAULTTONULL))
		rc = s.rc;
	else
	{
		RECT a = WndMain_DockAreaFull();
		MapWindowPoints(g_hwndMain, NULL, (POINT*)&a, 2);
		rc = { a.right - 400, a.top + 40, a.right - 20, min((int)a.bottom - 20, (int)a.top + 820) };
	}
	g_hwndGroup = CreateWindowExA(WS_EX_CONTROLPARENT, "eqdPanelGroup", "Panels", WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_CLIPCHILDREN,
		rc.left, rc.top, rc.right - rc.left, rc.bottom - rc.top, g_hwndMain, NULL, g_qeglobals.d_hInstance, NULL);
	if (g_hwndGroup)
		Window::DarkTitleBar(g_hwndGroup);	// the dark rounded Windows caption, like the other popups
}

// the panels go into the group or back into the tiled layout, as the preference says
static void Group_Sync()
{
	if (!WndMain_CustomActive())
		return;
	if (!g_cfgUI.PanelsDocked)
	{
		Group_Load();
		for (int m : g_groupTabs)
		{
			if (!Tree_Has(m))
				continue;
			bool showing = false;
			for (const dockNode_t &n : g_tree)
				showing |= n.leaf && n.member == m;
			Tree_Remove(m);
			g_groupTaken.push_back(m);
			if (!g_groupShown || showing)
				g_groupActive = m;
			g_groupShown = true;	// a layout that has the panels opens the window
		}
		g_groupWas = true;
		return;
	}
	if (!g_groupWas)
		return;
	g_groupWas = false;
	if (g_groupShown)
	{	// the ones that came from the tiled layout go back where they were; none: the tab that shows
		if (g_groupTaken.empty())
			g_groupTaken.push_back(g_groupActive);
		for (auto it = g_groupTaken.rbegin(); it != g_groupTaken.rend(); ++it)
		{
			WndMain_MemberEnsure(*it);
			Tree_Insert(*it);
		}
	}
	g_groupTaken.clear();
}

// the panels into the window, the shown tab filling it; hidden when the preference is off
static void Group_Place()
{
	if (!Group_On())
	{
		if (g_hwndGroup && IsWindowVisible(g_hwndGroup))
			ShowWindow(g_hwndGroup, SW_HIDE);
		return;
	}
	Group_Create();
	if (!g_hwndGroup)
		return;
	if (!WndMain_IsPanel(g_groupActive))
		g_groupActive = M_ENT;
	SetWindowTextA(g_hwndGroup, WndMain_MemberTitle(g_groupActive));	// the caption names the panel that shows
	if (g_groupShown)
		WndMain_MemberEnsure(g_groupActive);
	RECT b = Group_Body();
	std::vector<HWND> shown;
	for (int m : g_groupTabs)
	{
		if (!WndMain_MemberHwnd(m))
			continue;	// Layers and Surface are made when first shown
		WndMain_MemberDock(m, g_hwndGroup);
		HWND h = WndMain_MemberHwnd(m);
		if (!h)
			continue;
		if (m != g_groupActive || !g_groupShown)
		{
			if (IsWindowVisible(h))
				ShowWindow(h, SW_HIDE);
			continue;
		}
		SetWindowPos(h, NULL, b.left, b.top, b.right - b.left, b.bottom - b.top, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOCOPYBITS);
		if (!IsWindowVisible(h))
		{
			if (WndMain_IsFrame(m))
				ShowWindow(h, SW_SHOWNA);
			else
				WndMain_MemberWindow(m)->Show();
			if (m == M_TEX)
				g_wndTexture->texv->Refresh();	// it may have missed updates while hidden
		}
		if (m == M_TEX)
			WndMain_TexFloatLayout();
		shown.push_back(h);
	}
	if (g_groupShown != (IsWindowVisible(g_hwndGroup) != FALSE))
		ShowWindow(g_hwndGroup, g_groupShown ? SW_SHOWNA : SW_HIDE);
	InvalidateRect(g_hwndGroup, NULL, FALSE);
	for (HWND h : shown)
		RedrawWindow(h, NULL, NULL, RDW_INVALIDATE | RDW_FRAME | RDW_ALLCHILDREN);
}

static bool Group_Showing() { return g_groupShown && g_hwndGroup && IsWindowVisible(g_hwndGroup); }

// the selection changed to another sort of thing: show its tab, if the window is open. Layers and
// the Outliner stay only when the selection was made in them (the mouse is over the panel)
static void Group_SelectTab(int m)
{
	if (!Group_Showing() || g_groupActive == m)
		return;
	if ((g_groupActive == M_LAYERS || g_groupActive == M_OUTLINER) && WndMain_MouseInMember(g_groupActive))
		return;
	g_groupActive = m;
	Group_Place();
	WndMain_UpdatePanelButtons();
}

// toolbar, menu and shortcut: a panel's command opens the window on its tab, or closes it when that tab shows
static void Group_Toggle(int m)
{
	if (g_groupShown && g_groupActive == m)
		g_groupShown = false;
	else
	{
		g_groupShown = true;
		g_groupActive = m;
	}
	Group_Place();
	WndMain_UpdatePanelButtons();
	if (g_groupShown && m == M_TEX)
		g_wndTexture->texv->Refresh();
}

// Preferences > Docked panels changed
void WndMain_PanelDockChanged()
{
	WndMain_ApplyDock();
	WndMain_UpdatePanelButtons();
}

/*
==============
WndMain_CustomShow

open or close a pane of the custom layout; one that never had a spot gets the middle
=============
*/
static void WndMain_CustomShow(int m, bool show)
{
	if (Group_Takes(m))
	{	// the panel group opens or closes as a whole
		g_groupShown = show;
		if (show)
			g_groupActive = m;
		Group_Place();
		WndMain_UpdatePanelButtons();
		return;
	}
	if (show)
	{
		WndMain_MemberEnsure(m);
		Tree_Insert(m);
	}
	else
		Tree_Remove(m);
	Tree_Sync();
	WndMain_ApplyDock();
	if (show && m == M_CONSOLE)
		g_wndConsole->ScrollToEnd();
	if (show && m == M_TEX)
		g_wndTexture->texv->Refresh();	// it may have missed updates while hidden
}

// the view and panel commands, in the custom layout
bool WndMain_CustomToggleCmd(int cmd)
{
	if (!WndMain_CustomActive())
		return false;
	int m;
	switch (cmd)
	{
	case ID_VIEW_CAMERA:	m = M_CAM; break;
	case ID_VIEW_TOGGLE_XY:	m = M_TOP; break;
	case ID_VIEW_TOGGLE_XZ:	m = M_FRONT; break;
	case ID_VIEW_TOGGLE_YZ:	m = M_SIDE; break;
	case ID_VIEW_TEXTURE:	m = M_TEX; break;
	case ID_VIEW_ENTITY:	m = M_ENT; break;
	case ID_VIEW_LEVEL:		m = M_LAYERS; break;
	case ID_TEXTURES_INSPECTOR:	m = M_SURF; break;
	case ID_EDIT_ENTITYINFO:	m = M_OUTLINER; break;
	default: return false;
	}
	if (Group_Takes(m))
	{
		Group_Toggle(m);
		return true;
	}
	WndMain_CustomShow(m, !g_custom.shown[m]);
	return true;
}

// the entity color picker and such want the Entity panel up
bool WndMain_CustomEntity()
{
	if (!WndMain_CustomActive())
		return false;
	if (Group_Takes(M_ENT) ? !(g_groupShown && g_groupActive == M_ENT) : !g_custom.shown[M_ENT])
		WndMain_CustomShow(M_ENT, true);
	g_wndEntity->Focus();
	return true;
}

/*
==============================================================================

	SAVED LAYOUTS

	Window > Save Layout As... keeps the tiled custom layout under a name; the
	names show up under Presets, the one in use checked

==============================================================================
*/

#define MAX_PRESETS 32
struct layoutPreset_t {
	char			name[32];
	customDock_t	dock;		// tiled
	BOOL			floating;	// saved while floating: screen holds the windows instead
	char			tree[1024];	// split panes
	RECT			screen[NUM_MEMBERS];	// visible frames
};
static layoutPreset_t g_presets[MAX_PRESETS];
static int	g_nPresets;

// one text file per layout in "layouts" next to the exe, to copy and share

static std::string WndMain_LayoutDir()
{
	char path[MAX_PATH];
	GetModuleFileNameA(NULL, path, MAX_PATH);
	std::string s(path);
	return s.substr(0, s.find_last_of('\\') + 1) + "layouts\\";
}

static std::string WndMain_LayoutFile(const char *name)
{
	std::string file;
	for (const char *c = name; *c; c++)
		file += strchr("\\/:*?\"<>|", *c) ? '_' : *c;
	return WndMain_LayoutDir() + file + ".layout";
}

static bool WndMain_WriteLayout(const layoutPreset_t &p)
{
	CreateDirectoryA(WndMain_LayoutDir().c_str(), NULL);
	FILE *f = fopen(WndMain_LayoutFile(p.name).c_str(), "w");
	if (!f)
		return false;
	fprintf(f, "// Slipgate window layout\n");
	fprintf(f, "// tree: S v|h share first second, L window. window: shown, floating spot l t r b (screen pixels)\n");
	fprintf(f, "name %s\n", p.name);
	fprintf(f, "floating %d\n", p.floating ? 1 : 0);
	if (!p.floating)
		fprintf(f, "tree %s\n", p.tree);
	for (int m = 0; m < NUM_MEMBERS; m++)
	{
		const paneFrac_t &r = p.dock.rc[m];
		const RECT &s = p.screen[m];
		fprintf(f, "%-9s %d %d  %.4f %.4f %.4f %.4f  %ld %ld %ld %ld\n", g_szMemberKeys[m],
			p.dock.shown[m] ? 1 : 0, p.dock.placed[m] ? 1 : 0, r.l, r.t, r.r, r.b, s.left, s.top, s.right, s.bottom);
	}
	fclose(f);
	return true;
}

static bool WndMain_ParseLayout(const std::string &path, layoutPreset_t &p)
{
	FILE *f = fopen(path.c_str(), "r");
	if (!f)
		return false;
	memset(&p, 0, sizeof(p));
	char line[512];
	while (fgets(line, sizeof(line), f))
	{
		line[strcspn(line, "\r\n")] = 0;
		if (!strncmp(line, "name ", 5))
		{
			strncpy(p.name, line + 5, sizeof(p.name) - 1);
			continue;
		}
		if (!strncmp(line, "tree ", 5))
		{
			strncpy(p.tree, line + 5, sizeof(p.tree) - 1);
			continue;
		}
		int v;
		if (sscanf(line, "floating %d", &v) == 1)
		{
			p.floating = v != 0;
			continue;
		}
		char key[32];
		int shown, placed;
		paneFrac_t r;
		long sl, st, sr, sb;
		if (sscanf(line, "%31s %d %d %f %f %f %f %ld %ld %ld %ld", key, &shown, &placed, &r.l, &r.t, &r.r, &r.b, &sl, &st, &sr, &sb) != 11)
			continue;
		for (int m = 0; m < NUM_MEMBERS; m++)
			if (!_stricmp(key, g_szMemberKeys[m]))
			{
				p.dock.shown[m] = shown != 0;
				p.dock.placed[m] = placed != 0 && r.r > r.l && r.b > r.t;
				p.dock.rc[m] = { max(0.0f, min(1.0f, r.l)), max(0.0f, min(1.0f, r.t)), max(0.0f, min(1.0f, r.r)), max(0.0f, min(1.0f, r.b)) };
				p.screen[m] = { sl, st, sr, sb };
			}
	}
	fclose(f);
	if (!p.name[0])	// no name line: the file name
	{
		std::string n = path.substr(path.find_last_of('\\') + 1);
		strncpy(p.name, n.substr(0, n.rfind('.')).c_str(), sizeof(p.name) - 1);
	}
	return true;
}

// the layouts folder, read again each time the menu opens so copied-in files show up
// the layouts that ship with the editor, written to layouts\ once if missing
static const char *g_defaultLayouts[][2] = {
	{ "4 Views",
		"// Slipgate window layout\r\n"
		"// tree: S v|h share first second, L window. window: shown, floating spot l t r b (screen pixels)\r\n"
		"name 4 Views\r\n"
		"floating 0\r\n"
		"tree S v 0.4932 S h 0.5492 L camera L side S h 0.6750 L top L front\r\n"
		"camera    1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"top       1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"front     1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"side      1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"z         0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"console   0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"textures  0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"entity    0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"layers    0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"surface   0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
	},
	{ "3D + Side Panel",
		"// Slipgate window layout\r\n"
		"// tree: S v|h share first second, L window. window: shown, floating spot l t r b (screen pixels)\r\n"
		"name 3D + Side Panel\r\n"
		"floating 0\r\n"
		"tree S v 0.8022 L camera S h 0.2192 L layers T 3 surface surface entity textures\r\n"
		"camera    1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"top       0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"front     0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"side      0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"z         0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"console   0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"textures  1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"entity    1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"layers    1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"surface   1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
	},
	{ "4 Views + Panels",
		"// Slipgate window layout\r\n"
		"// tree: S v|h share first second, L window. window: shown, floating spot l t r b (screen pixels)\r\n"
		"name 4 Views + Panels\r\n"
		"floating 0\r\n"
		"tree S v 0.4053 S h 0.5542 L camera L textures S v 0.6947 S h 0.6824 L top T 2 side side front S h 0.2067 L layers T 2 surface entity surface\r\n"
		"camera    1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"top       1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"front     1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"side      1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"z         0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"console   0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"textures  1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"entity    1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"layers    1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"surface   1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
	},
	{ "Radiant",
		"// Slipgate window layout\r\n"
		"// tree: S v|h share first second, L window. window: shown, floating spot l t r b (screen pixels)\r\n"
		"name Radiant\r\n"
		"floating 0\r\n"
		"tree S h 0.8991 S v 0.4932 S v 0.0492 L z L top S h 0.7199 L camera L textures L console\r\n"
		"camera    1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"top       1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"front     0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"side      0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"z         1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"console   1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"textures  1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"entity    0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"layers    0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"surface   0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
	},
	{ "QE3+",
		"// Slipgate window layout\r\n"
		"// tree: S v|h share first second, L window. window: shown, floating spot l t r b (screen pixels)\r\n"
		"name QE3+\r\n"
		"floating 0\r\n"
		"tree S v 0.0236 L z S v 0.5585 L top S v 0.6806 S h 0.6542 L camera L textures S h 0.1555 L layers T 2 entity entity surface\r\n"
		"camera    1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"top       1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"front     0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"side      0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"z         1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"console   0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"textures  1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"entity    1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"layers    1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"surface   1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
	},
	{ "QE3.2+",
		"// Slipgate window layout\r\n"
		"// tree: S v|h share first second, L window. window: shown, floating spot l t r b (screen pixels)\r\n"
		"name QE3.2+\r\n"
		"floating 0\r\n"
		"tree S v 0.9669 S v 0.5000 S h 0.5622 L camera L textures L top L z\r\n"
		"camera    1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"top       1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"front     0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"side      0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"z         1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"console   0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"textures  1 1  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"entity    0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"layers    0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
		"surface   0 0  0.0000 0.0000 0.0000 0.0000  0 0 0 0\r\n"
	},
};

static int WndMain_DefaultLayoutIndex(const char *name)
{
	for (int i = 0; i < (int)(sizeof(g_defaultLayouts) / sizeof(g_defaultLayouts[0])); i++)
		if (!_stricmp(name, g_defaultLayouts[i][0]))
			return i;
	return -1;
}

static void WndMain_ReadPresets()
{
	// the shipped layouts are written back whenever one is missing (a fresh or cleaned build folder);
	// they can't be deleted from Edit Layouts, and the user's own copy under the same name wins
	const int numDefaults = (int)(sizeof(g_defaultLayouts) / sizeof(g_defaultLayouts[0]));
	{
		std::string dir = WndMain_LayoutDir();
		CreateDirectoryA(dir.c_str(), NULL);
		for (int i = 0; i < numDefaults; i++)
		{
			const char *const *d = g_defaultLayouts[i];
			std::string path = dir + d[0] + ".layout";
			if (GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES)
				continue;	// the user's own copy wins
			if (FILE *f = fopen(path.c_str(), "wb"))
			{
				fwrite(d[1], 1, strlen(d[1]), f);
				fclose(f);
			}
		}
	}
	// layouts saved by earlier builds in the registry move to files once
	BOOL imported = FALSE;
	LONG lSize = sizeof(imported);
	if (!Sys_RegistryLoadInfo("LayoutsImported", &imported, &lSize) || !imported)
	{
		for (int i = 0; i < 8; i++)
		{
			char key[32];
			layoutPreset_t p;
			lSize = sizeof(p);
			sprintf(key, "LayoutPreset%i", i);
			if (Sys_RegistryLoadInfo(key, &p, &lSize) && lSize == sizeof(p) && p.name[0])
			{
				p.name[sizeof(p.name) - 1] = 0;
				WndMain_WriteLayout(p);
			}
		}
		imported = TRUE;
		Sys_RegistrySaveInfo("LayoutsImported", &imported, sizeof(imported));
	}

	g_nPresets = 0;
	WIN32_FIND_DATAA fd;
	std::string dir = WndMain_LayoutDir();
	HANDLE find = FindFirstFileA((dir + "*.layout").c_str(), &fd);
	if (find == INVALID_HANDLE_VALUE)
		return;
	do
	{
		if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && WndMain_ParseLayout(dir + fd.cFileName, g_presets[g_nPresets])
			&& !g_presets[g_nPresets].floating)	// old floating layouts: skipped, floating mode is gone
			g_nPresets++;
	} while (g_nPresets < MAX_PRESETS && FindNextFileA(find, &fd));
	FindClose(find);
	// shipped ones first in their own order, then the user's alphabetically
	std::sort(g_presets, g_presets + g_nPresets, [](const layoutPreset_t &a, const layoutPreset_t &b) {
		int da = WndMain_DefaultLayoutIndex(a.name), db = WndMain_DefaultLayoutIndex(b.name);
		if (da != db)
			return (unsigned)da < (unsigned)db;	// -1 (custom) sorts last
		return _stricmp(a.name, b.name) < 0;
	});
}

static char g_szLayoutName[32];
static const char *g_szLayoutDlgTitle = "Save Layout As";

static INT_PTR CALLBACK WndMain_LayoutNameDlgProc(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
	{
	case WM_INITDIALOG:
		SetWindowTextA(hwndDlg, g_szLayoutDlgTitle);
		SendDlgItemMessage(hwndDlg, IDC_EDIT_NEWNAME, EM_LIMITTEXT, sizeof(g_szLayoutName) - 1, 0);
		SetDlgItemTextA(hwndDlg, IDC_EDIT_NEWNAME, g_szLayoutName);
		SendDlgItemMessage(hwndDlg, IDC_EDIT_NEWNAME, EM_SETSEL, 0, -1);
		return TRUE;
	case WM_COMMAND:
		if (LOWORD(wParam) == IDOK)
		{
			GetDlgItemTextA(hwndDlg, IDC_EDIT_NEWNAME, g_szLayoutName, sizeof(g_szLayoutName));
			EndDialog(hwndDlg, g_szLayoutName[0] ? 1 : 0);
		}
		else if (LOWORD(wParam) == IDCANCEL)
			EndDialog(hwndDlg, 0);
		return 0;
	}
	return 0;
}

bool WndMain_CanSaveLayout() { return WndMain_ViewsFloating() || WndMain_CustomActive(); }

/*
==============
WndMain_SaveLayoutAs

tiled or floating, as it is now. the same name overwrites; when all slots
are used the last one goes
==============
*/
void WndMain_SaveLayoutAs()
{
	bool floating = WndMain_ViewsFloating();
	if (!floating && !WndMain_CustomActive())
		return;
	strcpy(g_szLayoutName, g_szCurPreset);
	if (DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_NEWNAME), g_hwndMain, WndMain_LayoutNameDlgProc) != 1)
		return;

	layoutPreset_t p;
	memset(&p, 0, sizeof(p));
	strcpy(p.name, g_szLayoutName);
	p.dock = g_custom;
	p.floating = floating;
	if (!floating)
		strncpy(p.tree, Tree_ToString().c_str(), sizeof(p.tree) - 1);
	if (floating)
		for (int m = 0; m < NUM_MEMBERS; m++)
		{
			p.dock.shown[m] = WndMain_MemberOpen(m);
			if (p.dock.shown[m])
				p.screen[m] = WndMain_VisibleRect(WndMain_MemberHwnd(m));
		}
	if (!WndMain_WriteLayout(p))
	{
		Log::Print(_S("Couldn't write %s\n") << WndMain_LayoutFile(p.name).c_str());
		return;
	}
	strcpy(g_szCurPreset, p.name);
	Log::Print(_S("Saved window layout \"%s\" to %s\n") << p.name << WndMain_LayoutFile(p.name).c_str());
}

/*
==============
WndMain_EditLayouts

Window > Edit Layouts...: rename or delete the user's own layouts. the shipped
ones can't be changed
==============
*/
static void WndMain_FillLayoutList(HWND dlg)
{
	HWND list = GetDlgItem(dlg, IDC_EL_LIST);
	SendMessage(list, LB_RESETCONTENT, 0, 0);
	WndMain_ReadPresets();
	for (int i = 0; i < g_nPresets; i++)
	{
		if (WndMain_DefaultLayoutIndex(g_presets[i].name) >= 0)
			continue;	// the shipped ones can't be changed: not listed
		std::string s = g_presets[i].name;
		int at = (int)SendMessageA(list, LB_ADDSTRING, 0, (LPARAM)s.c_str());
		SendMessage(list, LB_SETITEMDATA, at, i);
	}
}

static void WndMain_EditLayoutButtons(HWND dlg)
{
	int sel = (int)SendDlgItemMessage(dlg, IDC_EL_LIST, LB_GETCURSEL, 0, 0);
	bool own = sel >= 0 && WndMain_DefaultLayoutIndex(g_presets[SendDlgItemMessage(dlg, IDC_EL_LIST, LB_GETITEMDATA, sel, 0)].name) < 0;
	EnableWindow(GetDlgItem(dlg, IDC_EL_RENAME), own);
	EnableWindow(GetDlgItem(dlg, IDC_EL_DELETE), own);
}

static INT_PTR CALLBACK WndMain_EditLayoutsDlgProc(HWND hwndDlg, UINT uMsg, WPARAM wParam, LPARAM lParam)
{
	INT_PTR themed;
	if (Theme::Dialog(hwndDlg, uMsg, wParam, lParam, themed))
		return themed;

	switch (uMsg)
	{
	case WM_INITDIALOG:
		WndMain_FillLayoutList(hwndDlg);
		WndMain_EditLayoutButtons(hwndDlg);
		return TRUE;
	case WM_COMMAND:
	{
		int sel = (int)SendDlgItemMessage(hwndDlg, IDC_EL_LIST, LB_GETCURSEL, 0, 0);
		int n = sel >= 0 ? (int)SendDlgItemMessage(hwndDlg, IDC_EL_LIST, LB_GETITEMDATA, sel, 0) : -1;
		switch (LOWORD(wParam))
		{
		case IDC_EL_LIST:
			if (HIWORD(wParam) == LBN_SELCHANGE)
				WndMain_EditLayoutButtons(hwndDlg);
			break;
		case IDC_EL_RENAME:
		{
			if (n < 0 || WndMain_DefaultLayoutIndex(g_presets[n].name) >= 0)
				break;
			layoutPreset_t p = g_presets[n];
			strcpy(g_szLayoutName, p.name);
			g_szLayoutDlgTitle = "Rename Layout";
			INT_PTR ok = DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_NEWNAME), hwndDlg, WndMain_LayoutNameDlgProc);
			g_szLayoutDlgTitle = "Save Layout As";
			if (ok != 1 || !strcmp(g_szLayoutName, p.name))
				break;
			if (WndMain_DefaultLayoutIndex(g_szLayoutName) >= 0)
			{
				Theme::Message(hwndDlg, "That name belongs to a built-in layout.", "Rename Layout", MB_OK | MB_ICONWARNING);
				break;
			}
			std::string oldFile = WndMain_LayoutFile(p.name);
			strcpy(p.name, g_szLayoutName);
			if (WndMain_WriteLayout(p))
			{
				if (_stricmp(oldFile.c_str(), WndMain_LayoutFile(p.name).c_str()))
					DeleteFileA(oldFile.c_str());
				if (!_stricmp(g_szCurPreset, g_presets[n].name))
					strcpy(g_szCurPreset, p.name);
			}
			WndMain_FillLayoutList(hwndDlg);
			WndMain_EditLayoutButtons(hwndDlg);
			break;
		}
		case IDC_EL_DELETE:
		{
			if (n < 0 || WndMain_DefaultLayoutIndex(g_presets[n].name) >= 0)
				break;
			char msg[96];
			sprintf(msg, "Delete the layout \"%s\"?", g_presets[n].name);
			if (Theme::Message(hwndDlg, msg, "Edit Layouts", MB_YESNO | MB_ICONQUESTION) != IDYES)
				break;
			DeleteFileA(WndMain_LayoutFile(g_presets[n].name).c_str());
			if (!_stricmp(g_szCurPreset, g_presets[n].name))
				g_szCurPreset[0] = 0;
			WndMain_FillLayoutList(hwndDlg);
			WndMain_EditLayoutButtons(hwndDlg);
			break;
		}
		case IDCANCEL:
		case IDOK:
			EndDialog(hwndDlg, 0);
			break;
		}
		return 0;
	}
	}
	return 0;
}

void WndMain_EditLayouts()
{
	DialogBox(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDD_EDITLAYOUTS), g_hwndMain, WndMain_EditLayoutsDlgProc);
}

/*
==============
WndMain_LoadLayout
==============
*/
void WndMain_LoadLayout(int n)
{
	if (n < 0 || n >= g_nPresets)	// as listed when the menu opened
		return;
	layoutPreset_t &p = g_presets[n];
	if (g_nLayout == LAYOUT_C)
		g_nLayout = LAYOUT_A;	// the side panel goes; the inspectors become panes
	if (p.floating)
		return;	// floating layouts are no longer supported (not listed either)
	{
		if (!Tree_FromString(p.tree))
			return;
		g_bCustomDock = true;
		g_bFloatViews = false;
		WndMain_ApplyDock();
		for (int m = 0; m < NUM_MEMBERS; m++)
			if (g_custom.shown[m] && !WndMain_MemberHwnd(m))
			{
				WndMain_MemberEnsure(m);	// Layers, Surface Inspector
				WndMain_ApplyDock();
			}
	}
	strcpy(g_szCurPreset, p.name);
	WndMain_UpdateWindows(W_XY | W_CAMERA);
}

/*
==============
WndMain_FillPresetMenu

saved layouts go under the three built-in presets
==============
*/
static HMENU WndMain_FindSubMenu(HMENU menu, UINT id)
{
	int n = GetMenuItemCount(menu);
	for (int i = 0; i < n; i++)
	{
		HMENU sub = GetSubMenu(menu, i);
		if (!sub)
		{
			if (GetMenuItemID(menu, i) == id)
				return menu;
			continue;
		}
		HMENU found = WndMain_FindSubMenu(sub, id);
		if (found)
			return found;
	}
	return NULL;
}

void WndMain_FillPresetMenu(HMENU hMenu)
{
	HMENU presets = WndMain_FindSubMenu(hMenu, ID_WINDOW_SPLITPANES);
	for (int i = 0; !presets && i < MAX_PRESETS; i++)
		presets = WndMain_FindSubMenu(hMenu, ID_WINDOW_PRESET0 + i);	// the note was swapped for layouts
	if (!presets)
		return;
	WndMain_ReadPresets();
	while (GetMenuItemCount(presets) > 1)
		DeleteMenu(presets, 1, MF_BYPOSITION);	// the first item stays: it's how the popup is found
	// the anchor: hidden when there are layouts, a greyed note when there are none
	ModifyMenuA(presets, 0, MF_BYPOSITION | MF_STRING | MF_GRAYED, ID_WINDOW_SPLITPANES, "(no layouts)");
	bool dropNote = g_nPresets > 0;
	for (int i = 0; i < g_nPresets; i++)
	{
		if (i > 0 && WndMain_DefaultLayoutIndex(g_presets[i].name) < 0 && WndMain_DefaultLayoutIndex(g_presets[i - 1].name) >= 0)
			AppendMenuA(presets, MF_SEPARATOR, 0, NULL);	// the user's own below the shipped ones
		bool on = !_stricmp(g_presets[i].name, g_szCurPreset) && (WndMain_CustomActive() || WndMain_ViewsFloating());
		AppendMenuA(presets, MF_STRING | (on ? MF_CHECKED : MF_UNCHECKED), ID_WINDOW_PRESET0 + i, g_presets[i].name);
	}
	if (dropNote)
		DeleteMenu(presets, 0, MF_BYPOSITION);
}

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
	bool wasOwn = WndMain_CustomActive() || WndMain_ViewsFloating();
	g_bCustomDock = false;		// a built-in preset docks everything its own way
	g_bFloatViews = false;
	for (int i = 0; i < 3; i++)
		if (g_wndGrid[i]->gv->GetAxis() != (i + 2) % 3)
			g_wndGrid[i]->SetAxis((i + 2) % 3);	// Tab may have changed them; the presets swap panes instead
	g_szCurPreset[0] = 0;
	if (layout == g_nLayout && !wasOwn)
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
	Sys_RegistrySaveInfo("DockZ", &g_bDockZ, sizeof(g_bDockZ));
	Sys_RegistrySaveInfo("DockZWidth", &g_nZWidth, sizeof(g_nZWidth));
	Sys_RegistrySaveInfo("FloatViews", &g_bFloatViews, sizeof(g_bFloatViews));
	BOOL unlock2D = g_bUnlock2D;
	Sys_RegistrySaveInfo("Unlock2D", &unlock2D, sizeof(unlock2D));
	if (WndMain_ViewsFloating())
	{
		g_bDockZ = g_wndZ->IsOpen();
		g_bDockConsole = g_wndConsole->IsOpen();
	}
	for (int m = 0; m < NUM_MEMBERS; m++)
	{
		if (g_nLayout == LAYOUT_C && (m == M_TEX || m == M_ENT || m == M_LAYERS || m == M_SURF))
			continue;	// in the side panel; keep what the 4-view layouts had
		g_savedShown[m] = WndMain_CustomActive() ? g_custom.shown[m] : WndMain_MemberOpen(m);
	}
	Sys_RegistrySaveInfo("PanelsShown", g_savedShown, sizeof(g_savedShown));
	Group_Save();
	int axes[3];
	for (int i = 0; i < 3; i++)
		axes[i] = g_wndGrid[i]->gv->GetAxis();
	Sys_RegistrySaveInfo("GridAxes", axes, sizeof(axes));
	float gridViews[16];
	GridView_SaveAll(gridViews);
	Sys_RegistrySaveInfo("GridViews", gridViews, sizeof(gridViews));
	Sys_RegistrySaveInfo("CustomDockOn", &g_bCustomDock, sizeof(g_bCustomDock));
	char treeBuf[1024] = {};
	strncpy(treeBuf, Tree_ToString().c_str(), sizeof(treeBuf) - 1);
	Sys_RegistrySaveInfo("CustomTree", treeBuf, sizeof(treeBuf));
	Sys_RegistrySaveInfo("CustomPresetName", g_szCurPreset, sizeof(g_szCurPreset));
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

	// the texture browser and wad list sit inside the Textures frame (tabbed pane or floating),
	// so the main window's direct child under the mouse is the frame: walk up from the real one
	for (HWND h = WindowFromPoint(point); h && h != g_hwndMain; h = GetAncestor(h, GA_PARENT))
		if (h == g_wndTexture->wHwnd || (g_hwndTexList && h == g_hwndTexList))
			return h;

	// the floating panel group: the panel showing in it (Entity, Surface, Layers) gets the wheel
	if (g_hwndGroup && GetAncestor(WindowFromPoint(point), GA_ROOT) == g_hwndGroup)
	{
		for (HWND h = WindowFromPoint(point); h && h != g_hwndGroup; h = GetAncestor(h, GA_PARENT))
			if (GetAncestor(h, GA_PARENT) == g_hwndGroup)
				return h;
		return g_hwndGroup;
	}

	// floating inspectors aren't children of the main window
	hwnd = GetAncestor(WindowFromPoint(point), GA_ROOT);
	if (hwnd == g_wndTexture->wHwnd || hwnd == g_wndEntity->wHwnd || (g_wndOutliner && hwnd == g_wndOutliner->wHwnd) || (hwnd && (hwnd == g_hwndSurfaceDlg || hwnd == g_hwndTexPick)))
		return hwnd;
	for (int v = 0; v < NUM_VIEWS; v++)	// Float Windows
		if (hwnd && WndMain_ViewWindow(v)->floating && hwnd == WndMain_ViewWindow(v)->wHwnd)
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
	Outliner_Create();

	g_shell = new ImGuiShell();	// pane headers and tabs, under the panels
	g_shell->Initialize();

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
	lSize = sizeof(shown);
	if (Sys_RegistryLoadInfo("DockZ", &shown, &lSize))
		g_bDockZ = shown;
	lSize = sizeof(shown);
	lSize = sizeof(shown);
	if (Sys_RegistryLoadInfo("Unlock2D", &shown, &lSize))
		g_bUnlock2D = shown != 0;
	lSize = sizeof(shown);
	bool wasFloating = Sys_RegistryLoadInfo("FloatViews", &shown, &lSize) && shown;	// floating mode is gone: dock instead
	g_bFloatViews = false;
	lSize = sizeof(shown);
	if (Sys_RegistryLoadInfo("CustomDockOn", &shown, &lSize))
		g_bCustomDock = shown;
	char treeBuf[1024] = {};
	lSize = sizeof(treeBuf);
	if (!Sys_RegistryLoadInfo("CustomTree", treeBuf, &lSize) || lSize != sizeof(treeBuf) || (treeBuf[1023] = 0, !Tree_FromString(treeBuf)))
		g_bCustomDock = false;
	char curPreset[sizeof(g_szCurPreset)];
	lSize = sizeof(curPreset);
	if (Sys_RegistryLoadInfo("CustomPresetName", curPreset, &lSize) && lSize == sizeof(curPreset))
	{
		curPreset[sizeof(curPreset) - 1] = 0;
		strcpy(g_szCurPreset, curPreset);
	}
	if (wasFloating)
		g_szCurPreset[0] = 0;	// it named a floating layout; no custom tree falls back to the first-run layout
	BOOL panelsShown[NUM_MEMBERS];
	lSize = sizeof(panelsShown);
	if (Sys_RegistryLoadInfo("PanelsShown", panelsShown, &lSize) && lSize > 0 && lSize <= (LONG)sizeof(panelsShown))
		memcpy(g_savedShown, panelsShown, lSize);	// shorter: saved before the newest panels
	int zw;
	lSize = sizeof(zw);
	if (Sys_RegistryLoadInfo("DockZWidth", &zw, &lSize))
		g_nZWidth = max(ZCOL_MIN, min(600, zw));
	bool firstRun = !g_bCustomDock && !g_bFloatViews && !g_szCurPreset[0];
	g_bDockReady = true;
	WndMain_ApplyDock();
	if (firstRun)
	{
		WndMain_ReadPresets();	// also writes the shipped layouts
		for (int i = 0; i < g_nPresets; i++)
			if (!_stricmp(g_presets[i].name, "3D + Side Panel"))
				WndMain_LoadLayout(i);
	}
	if (!WndMain_CustomActive() && g_savedShown[M_OUTLINER])
		g_wndOutliner->Show();	// floats in the side panel layout too
	if (!WndMain_CustomActive() && g_nLayout != LAYOUT_C)
	{
		// the floating inspectors come back as they were
		if (g_savedShown[M_ENT])
			g_wndEntity->Show();
		if (g_savedShown[M_TEX] && g_hwndTexFloat)
		{
			ShowWindow(g_hwndTexFloat, SW_SHOWNA);
			WndMain_TexFloatLayout();
		}
		if (g_savedShown[M_LAYERS])
			WndLevel_ShowFloating();
		if (g_savedShown[M_SURF])
			WndSurf_Create();
	}
	else if (WndMain_CustomActive() && (g_custom.shown[M_LAYERS] || g_custom.shown[M_SURF]))
	{
		// these two are made when opened
		if (g_custom.shown[M_LAYERS])
			WndMain_MemberEnsure(M_LAYERS);
		if (g_custom.shown[M_SURF])
			WndMain_MemberEnsure(M_SURF);
		WndMain_ApplyDock();
	}
	g_bStartupShown = false;
	int axes[3];
	lSize = sizeof(axes);
	if ((WndMain_CustomActive() || WndMain_ViewsFloating()) && Sys_RegistryLoadInfo("GridAxes", axes, &lSize) && lSize == sizeof(axes))
		for (int i = 0; i < 3; i++)
			if (axes[i] >= 0 && axes[i] <= 2)
				g_wndGrid[i]->SetAxis(axes[i]);
	float gridViews[16];	// 2D zoom + position from last time (a loaded map's own wins later)
	lSize = sizeof(gridViews);
	if (Sys_RegistryLoadInfo("GridViews", gridViews, &lSize) && lSize == sizeof(gridViews))
		GridView_LoadAll(gridViews);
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
			extern bool g_bAnimModelsDrawn, g_bSpinDrawn;
			if (Textures::animate && Textures::animDrawn)
				WndMain_UpdateWindows(W_CAMERA | W_TEXTURE);
			else if (g_bAnimModelsDrawn)
				WndMain_UpdateWindows(W_CAMERA);
			// spinning pickups need a smoother rate than the 10 Hz of the other animations
			static bool fast = false;
			if (g_bSpinDrawn != fast)
			{
				fast = g_bSpinDrawn;
				SetTimer(hWnd, QE_TIMERANIM, fast ? 33 : 100, NULL);
			}
			g_bSpinDrawn = false;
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
		Ext::InstallMenus(GetMenu(hWnd));	// items registered through ExtCmd.h
		Keys::Load(g_cfgEditor.Shortcuts);	// after the Ext commands, it needs their ids
		Keys::LabelMenu(GetMenu(hWnd), true);	// shortcut texts
		return 0;

	case WM_SIZE:
		// resize the status window
		MoveWindow(g_hwndStatus, -100, 100, 10, 10, true);
		WndMain_PackRebar();	// the toolbar along its whole side, its bands laid out for the new length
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
		if (div == DIV_NONE && (HWND)wParam == hWnd && WndMain_CustomActive())
		{	// a pane header moves the pane (its X is a plain button)
			int leaf = -1;
			if (WndMain_CloseAt(p) < 0 && WndMain_TabAt(p, &leaf) >= 0)
			{
				SetCursor(LoadCursor(NULL, IDC_SIZEALL));
				return TRUE;
			}
		}
		if (div == DIV_NONE)
			break;
		SetCursor(LoadCursor(NULL, (div == DIV_MAIN || div == DIV_LOWGRIDS || div == DIV_TEXLIST || div == DIV_ZCOL || div == DIV_CUSTOMX) ? IDC_SIZEWE : IDC_SIZENS));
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
		if (WndMain_ShellOn())
			g_shell->Redraw();	// a tab title or the lit pane may have changed
		return 0;
	}

	case WM_PARENTNOTIFY:
		if (LOWORD(wParam) == WM_LBUTTONDOWN || LOWORD(wParam) == WM_RBUTTONDOWN || LOWORD(wParam) == WM_MBUTTONDOWN)
		{
			POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			WndMain_SetActivePane(p);
		}
		break;
	case WM_ACTIVATEAPP:
		WndMain_PanelsTopmost(wParam != 0);
		break;
	case WM_ENABLE:	// a modal dialog: let it come above the panels
		WndMain_PanelsTopmost(wParam != 0 && WndMain_AppInFront());
		break;

	case WM_RBUTTONUP:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		if (WndMain_TabMouse(uMsg, p))
			return 0;
		break;
	}

	case WM_LBUTTONDOWN:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		if (WndMain_TabMouse(uMsg, p))
			return 0;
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
		g_fDragEdge = g_fHitEdge;
		if (g_nDragDivider == DIV_NONE)
			break;
		SetCapture(hWnd);
		if (WndMain_ShellOn())
			g_shell->Redraw();	// its grip lights up
		return 0;
	}

	case WM_LBUTTONUP:
	{
		POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
		if (WndMain_TabMouse(uMsg, p))
			return 0;
		if (g_nDragDivider == DIV_NONE)
			break;
		ReleaseCapture();
		return 0;
	}

	case WM_CAPTURECHANGED:
		g_nDragDivider = DIV_NONE;
		if (WndMain_ShellOn())
			g_shell->Redraw();	// the grip goes back
		if (g_nTabDrag >= 0 && (HWND)lParam != hWnd)
		{
			g_nTabDrag = -1;	// lost the mouse: no drop
			WndMain_ShowDropHint(NULL);
		}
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
		Prefabs::OnInitMenuPopup(GetMenu(hWnd), (HMENU)wParam);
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
				strncpy(s_tip, Keys::Tip((int)lpToolTipText->hdr.idFrom, szToolTip).c_str(), sizeof(s_tip) - 1);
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
		if (g_nTabDrag >= 0)
		{
			POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			WndMain_TabMouse(uMsg, p);
			return 0;
		}
		if (g_nDragDivider != DIV_NONE)
		{
			POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			WndMain_DragDivider(p);
			return 0;
		}
		{
			POINT p = { (short)LOWORD(lParam), (short)HIWORD(lParam) };
			WndMain_TabHover(&p);
		}
		if (Tool::HandleInput(uMsg, wParam, lParam))
			return 0;
		return 1;
	case WM_MOUSELEAVE:
		WndMain_TabHover(NULL);
		return 0;
	case WM_COMMAND:
	{
		if (Keys::OnCommand(LOWORD(wParam), !lParam && HIWORD(wParam) == 1))	// 1: an accelerator
			return 0;
		if (Tool::HandleInput(uMsg, wParam, lParam))
			return 0;
		LRESULT r = WndMain_Command(hWnd, wParam, lParam);
		WndMain_PanelsTopmost(WndMain_AppInFront());	// a panel may have just opened (never over another app)
		WndMain_UpdatePanelButtons();
		return r;
	}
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
		"Slipgate",													// window name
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
	g_qeAppName = QE_APP_NAME " v" QE_VERSION_STRING " DEBUG";
#else
	g_qeAppName = QE_APP_NAME " v" QE_VERSION_STRING;
#endif

	WndMain_LoadStateForWindow(g_hwndMain, "MainWindow");

	WndMain_CreateReBar(g_hwndMain, hInstance);
	WndMain_CreateStatusBar(g_hwndMain);

	{
		bool shown;
		long size = sizeof(shown);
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
		size = sizeof(shown);
		if (Sys_RegistryLoadInfo("ExternalTextures", &shown, &size))
			TexImages::enabled = shown;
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
	if (g_hwndRebar)	// the toolbars draw now, not after the views and the map have loaded
		RedrawWindow(g_hwndRebar, NULL, NULL, RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);

	WndMain_CreateViews();
}