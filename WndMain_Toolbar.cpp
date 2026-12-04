//==============================
//	WndMain_Toolbar.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Theme.h"
#include "WndMain.h"

/*
===============================================================

	TOOLBAR

===============================================================
*/

HWND g_hwndToolbar[REBARBANDCOUNT];
HWND g_hwndRebar;

const char qe_rebarRegKey[] = "QERebarLayout";

// one entry per band, in on-screen order
struct rebarBand_t {
	UINT id;
	UINT width;
	BOOL newRow;
	BOOL hidden;
};

struct qeRebarLayout_t {
	long nSize;
	long nCount;
	int iconSize;	// band widths only apply to the icon size they were saved at
	rebarBand_t bands[REBARBANDCOUNT];
};

static int s_iconPercent = 100;	// what the toolbars were actually built with

/*
==============
WndMain_RestoreRebarLayout
==============
*/
static void WndMain_RestoreRebarLayout()
{
	qeRebarLayout_t layout;
	long l = sizeof(layout);
	if (!Sys_RegistryLoadInfo(qe_rebarRegKey, &layout, &l) ||
		l != sizeof(layout) || layout.nSize != l || layout.nCount != REBARBANDCOUNT)
		return;

	// order first, since moving a band shifts the others
	for (int i = 0; i < REBARBANDCOUNT; i++)
	{
		int from = (int)SendMessage(g_hwndRebar, RB_IDTOINDEX, (WPARAM)layout.bands[i].id, 0);
		if (from >= 0 && from != i)
			SendMessage(g_hwndRebar, RB_MOVEBAND, (WPARAM)from, (LPARAM)i);
	}

	for (int i = 0; i < REBARBANDCOUNT; i++)
	{
		int at = (int)SendMessage(g_hwndRebar, RB_IDTOINDEX, (WPARAM)layout.bands[i].id, 0);
		if (at < 0)
			continue;

		REBARBANDINFO band = {};
		band.cbSize = REBARBANDINFO_V3_SIZE;
		band.fMask = RBBIM_STYLE;
		if (!SendMessage(g_hwndRebar, RB_GETBANDINFO, (WPARAM)at, (LPARAM)&band))
			continue;

		band.fStyle &= ~(RBBS_BREAK | RBBS_HIDDEN);
		if (layout.bands[i].newRow)
			band.fStyle |= RBBS_BREAK;
		if (layout.bands[i].hidden)
			band.fStyle |= RBBS_HIDDEN;
		if (layout.iconSize == s_iconPercent)
		{
			band.fMask |= RBBIM_SIZE;
			band.cx = layout.bands[i].width;
		}
		SendMessage(g_hwndRebar, RB_SETBANDINFO, (WPARAM)at, (LPARAM)&band);
	}
}

/*
==============
WndMain_SaveRebarPositions
==============
*/
void WndMain_SaveRebarPositions()
{
	qeRebarLayout_t layout = {};
	layout.nSize = sizeof(layout);
	layout.nCount = REBARBANDCOUNT;
	layout.iconSize = s_iconPercent;

	for (int i = 0; i < REBARBANDCOUNT; i++)
	{
		REBARBANDINFO band = {};
		band.cbSize = REBARBANDINFO_V3_SIZE;
		band.fMask = RBBIM_STYLE | RBBIM_ID | RBBIM_SIZE;
		if (!SendMessage(g_hwndRebar, RB_GETBANDINFO, (WPARAM)i, (LPARAM)&band))
			return;		// keep the last good layout

		layout.bands[i].id = band.wID;
		layout.bands[i].width = band.cx;
		layout.bands[i].newRow = !!(band.fStyle & RBBS_BREAK);
		layout.bands[i].hidden = !!(band.fStyle & RBBS_HIDDEN);
	}

	Sys_RegistrySaveInfo(qe_rebarRegKey, &layout, sizeof(layout));
}

/*
==============
WndMain_CreateToolBar
==============
*/
HWND WndMain_CreateToolBar(HWND hWnd, HINSTANCE hInst, int nIndex, TBBUTTON* tbbuttons, int nButtons)
{
	HWND			hwndTB;
	REBARBANDINFO	rbBand;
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
	SetWindowLong(hwndTB, GWL_STYLE, GetWindowLong(hwndTB, GWL_STYLE) | TBSTYLE_FLAT | TBSTYLE_TRANSPARENT);
	int percent = g_cfgUI.ToolbarSize == 150 || g_cfgUI.ToolbarSize == 200 ? g_cfgUI.ToolbarSize : 100;
	int iconSize = 16 * percent / 100;
	s_iconPercent = percent;
	static HIMAGELIST icons = Theme::ToolbarIcons(hInst, IDR_TOOLBAR2, iconSize, IDB_TOOLBAR24);
	SendMessage(hwndTB, TB_SETIMAGELIST, 0, (LPARAM)icons);
	static HIMAGELIST dimIcons = Theme::ToolbarIcons(hInst, IDR_TOOLBAR2, iconSize, IDB_TOOLBAR24, true);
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

	// Initialize REBARBANDINFO for all coolbar bands.
	rbBand.cbSize = REBARBANDINFO_V3_SIZE;// sizeof(REBARBANDINFO);
	rbBand.fMask = RBBIM_STYLE |		// fStyle is valid
		RBBIM_CHILD |		// hwndChild is valid
		RBBIM_CHILDSIZE |	// cxMinChild and cyMinChild are valid
		RBBIM_SIZE |		// cx is valid
		RBBIM_IDEALSIZE |	// cxIdeal is valid
		RBBIM_ID |			// wID is valid
		RBBIM_COLORS;		// clrFore/clrBack are valid
	rbBand.clrFore = Theme::Text;
	rbBand.clrBack = Theme::Panel;
	rbBand.fStyle = RBBS_CHILDEDGE | RBBS_GRIPPERALWAYS;
	rbBand.hwndChild = hwndTB;
	rbBand.cxMinChild = barSize;
	rbBand.cyMinChild = HIWORD(dwBtnSize);
	rbBand.cx = barSize;
	rbBand.cxIdeal = barSize;
	rbBand.wID = ID_TOOLBAR + nIndex;

	// Insert band into rebar.
	if (!SendMessage(hWnd, RB_INSERTBAND, (WPARAM)nIndex, (LPARAM)(LPREBARBANDINFO)&rbBand))
	{
		return NULL;
	}
	return hwndTB;
}


/*
==============
WndMain_CreateReBar
==============
*/
void WndMain_CreateReBar(HWND hWnd, HINSTANCE hInst)
{
	HWND		hwndRB;
	REBARINFO	rbi;
	INITCOMMONCONTROLSEX icex;

	// Ensure that the common control DLL is loaded. 
	InitCommonControls();
	icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
	icex.dwICC = ICC_COOL_CLASSES | ICC_BAR_CLASSES;
	InitCommonControlsEx(&icex);

	hwndRB = CreateWindowEx(
		WS_EX_TOOLWINDOW,	// extended window style
		REBARCLASSNAME,		// registered class name
		NULL,				// window name
		QE3_REBAR_STYLE,	// window style
		0, 0, 0, 0,			// window position and size
		hWnd,				// parent or owner window
		(HMENU)ID_REBAR,	// menu or child-window identifier
		hInst,				// application instance
		NULL);				// window-creation data

	if (!hwndRB)
		return;

	SetWindowTheme(hwndRB, L"", L"");
	SetWindowSubclass(hwndRB, Theme::RebarProc, 1, 0);
	SendMessage(hwndRB, RB_SETBKCOLOR, 0, (LPARAM)Theme::Panel);
	COLORSCHEME scheme = { sizeof(COLORSCHEME), Theme::Hot, Theme::Edge };
	SendMessage(hwndRB, RB_SETCOLORSCHEME, 0, (LPARAM)&scheme);

	// Initialize and send the REBARINFO structure.
	rbi.cbSize = sizeof(REBARINFO);	// Required when using this struct.
	rbi.fMask = 0;
	rbi.himl = (HIMAGELIST)NULL;
	if (!SendMessage(hwndRB, RB_SETBARINFO, 0, (LPARAM)&rbi))
		return;

	int tb = 0;

#define QEMAKETOOLBARBAND(x)	g_hwndToolbar[tb++] = WndMain_CreateToolBar(hwndRB, hInst, tb, (x), (sizeof(x)/sizeof(TBBUTTON)))

	TBBUTTON tb_file[] = {	// 0
		// bitmap, command, state, style, data, string
		{ 0, ID_FILE_NEW, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 1, ID_FILE_OPEN, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 2, ID_FILE_SAVE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 3, ID_FILE_SAVEAS, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_file);

	TBBUTTON tb_edit[] = {	// 1
		{ 6, ID_EDIT_CUT, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 7, ID_EDIT_COPY, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 8, ID_EDIT_PASTE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 14, ID_EDIT_FINDBRUSH, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 0, 0, TBSTATE_ENABLED, TBSTYLE_SEP, 0, 0 },
		{ 9, ID_SELECTION_CLONE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 10, ID_SELECTION_INVERT, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 11, ID_SELECTION_DELETE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 0, 0, TBSTATE_ENABLED, TBSTYLE_SEP, 0, 0 },
		{ 12, ID_EDIT_UNDO, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 13, ID_EDIT_REDO, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_edit);

	TBBUTTON tb_window[] = {	// 2
		{ 45, ID_VIEW_CONSOLE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 46, ID_VIEW_ENTITY, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 47, ID_VIEW_TEXTURE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 0, 0, TBSTATE_ENABLED, TBSTYLE_SEP, 0, 0 },
		{ 16, ID_EDIT_MAPINFO, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 17, ID_EDIT_ENTITYINFO, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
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

	TBBUTTON tb_csg[] = {	// 5
		{ 28, ID_SELECTION_CSGHOLLOW, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 29, ID_SELECTION_CSGSUBTRACT, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 30, ID_SELECTION_CSGMERGE, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_csg);

	TBBUTTON tb_tools[] = {	// 6
		{ 58, ID_TOOLS_DRAWBRUSHESTOOL, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 31, ID_SELECTION_CLIPPER, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 32, ID_SELECTION_DRAGEDGES, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 33, ID_SELECTION_DRAGVERTICES, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 57, ID_SELECTION_DRAGFACES, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_tools);

	TBBUTTON tb_ent[] = {	// 7
		{ 37, ID_SELECTION_UNGROUPENTITY, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 38, ID_SELECTION_CONNECT, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 39, ID_SELECTION_GROUPNEXTBRUSH, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_ent);

	TBBUTTON tb_czg[] = {	// 8
		{ 40, ID_PRIMITIVES_CZGCYLINDER1, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 41, ID_PRIMITIVES_CZGCYLINDER2, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_czg);

	TBBUTTON tb_tex[] = {	// 9
		{ 43, ID_TEXTURES_REPLACEALL, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 44, ID_TEXTURES_INSPECTOR, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_tex);

	TBBUTTON tb_view[] = {	// 10
		{ 59, ID_VIEW_FILTER_POPUP, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 48, ID_VIEW_NEXTVIEW, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 49, ID_VIEW_CENTERONSELECTION, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 0, 0, TBSTATE_ENABLED, TBSTYLE_SEP, 0, 0 },
		{ 51, ID_VIEW_CAMSPEED, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 52, ID_VIEW_CUBICCLIP, TBSTATE_ENABLED, TBSTYLE_CHECK, 0, 0 },
		{ 53, ID_VIEW_CUBICCLIPNEARER, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 54, ID_VIEW_CUBICCLIPFARTHER, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
	};
	QEMAKETOOLBARBAND(tb_view);

	TBBUTTON tb_misc[] = {	// 11
		{ 70, ID_MISC_BUILD, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 71, ID_MISC_BUILDSETTINGS, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 },
		{ 5, ID_HELP_ABOUT, TBSTATE_ENABLED, TBSTYLE_BUTTON, 0, 0 }
	};
	QEMAKETOOLBARBAND(tb_misc);

	assert(tb == REBARBANDCOUNT);

	g_hwndRebar = hwndRB;

	for (int i = 0; i < REBARBANDCOUNT; i++)
		SendMessage(g_hwndRebar, RB_SHOWBAND, (WPARAM)i, (LPARAM)TRUE);
	WndMain_RestoreRebarLayout();

	InvalidateRect(g_hwndRebar, NULL, FALSE);
}

