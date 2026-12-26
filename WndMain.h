//==============================
//	WndMain.h
//==============================

#ifndef __WND_MAIN_H__
#define __WND_MAIN_H__

#define REBARBANDCOUNT 15

extern HWND g_hwndMain;
extern HWND g_hwndStatus;
extern HWND g_hwndToolbar[REBARBANDCOUNT];
extern HWND g_hwndRebar;

class WndCamera;
class WndGrid;
class WndZChecker;
class WndTexture;
class WndEntity;
class WndConsole;

extern WndCamera	*g_wndCamera;
extern WndGrid		*g_wndGrid[4];
extern WndZChecker	*g_wndZ;
extern WndTexture	*g_wndTexture;
extern WndEntity	*g_wndEntity;
extern WndConsole	*g_wndConsole;

void	WndSplash_Create();
void	WndSplash_Destroy();

void	WndMain_SwapGridCam();
void	WndMain_CyclePane();
void	WndMain_SetInspectorMode(int nType);
HWND	WndMain_WindowForPoint(POINT point);
void WndMain_ToggleConsole();
void WndMain_ToggleStyleEditor();	// ImGui Style Editor over the dock area (Window menu)
void WndMain_ToggleTexFloat();	// the floating Textures panel (4-view layouts)
void WndMain_TexFloatSave();
bool WndMain_ConsoleShown();
void WndMain_ToggleZ();
bool WndMain_ZShown();
void WndMain_SplitLayout();		// the Split panes preset
bool WndMain_FloatViewsOn();
bool WndMain_CanSaveLayout();
bool WndMain_CustomLayoutOn();

// the dock chrome (pane headers, tabs, splitter grips) is drawn by the ImGui shell (ImGuiHost.cpp);
// the layout and its mouse handling stay here. rectangles are main window client coordinates
struct shellTab_t { const char *title; bool on; RECT r, x; };	// x: its close button
struct shellPane_t { RECT box, header, view; bool active, panel; int ntabs; shellTab_t tabs[12]; };	// view: the window inside; panel: a panel, not a 3D/2D view
struct shellGap_t { RECT gap; bool vert; bool dragging; };
bool WndMain_ShellPanes(std::vector<shellPane_t> &panes, std::vector<shellGap_t> &gaps, RECT &area);	// false: no tiled layout
bool WndMain_CustomToggleCmd(int cmd);
void WndMain_SnapFloating(HWND h, RECT *r, int sizingEdge);	// WM_MOVING (0) / WM_SIZING (WMSZ_)
bool WndMain_CaptionMenu(HWND h, WPARAM hit, LPARAM lParam);	// WM_NCRBUTTONUP: Close
bool WndMain_FrameContextMenu(HWND h, LPARAM lParam);	// WM_CONTEXTMENU on the frame: Close
int  WndMain_FloatHitTest(HWND h, LPARAM lParam);	// WM_NCHITTEST: wider sizing edges, 0 for default
void WndMain_SaveLayoutAs();
void WndMain_EditLayouts();
void WndMain_LoadLayout(int n);
void WndMain_FillPresetMenu(HMENU hMenu);
enum { LAYOUT_A, LAYOUT_B, LAYOUT_C, NUM_LAYOUTS };	// viewport layouts
enum { SIDE_ENTITIES, SIDE_SURFACES, SIDE_TEXTURES, NUM_SIDETABS };	// layout C panel, under the layers	// layout C panel
void	WndMain_ShowSideTab(int tab, bool focus);
bool	WndMain_LayersFolded();
void	WndMain_FoldLayers(bool fold);
void	WndMain_ShowView(int view);	// 0 3D, 1 top, 2 front, 3 left
void	WndMain_SelectionChanged();
void	WndMain_DefaultLayout(int nStyle);
int		WndMain_Layout();
bool	WndMain_SaveWindowStates();
bool	WndMain_LoadStateForWindow(HWND hWnd, const char *pszName);

void    WndMain_UpdateWindows(int bits);
void	WndMain_ForceUpdateWindows(int bits = 0);

void	WndMain_UpdateTitle();
void	WndMain_CreateViews();
void	WndMain_Create();


// WndMain_Menu
LONG WINAPI WndMain_Command(HWND hWnd, WPARAM wParam, LPARAM lParam);
void	WndMain_CheckMenuItem(HMENU hMenu, unsigned item, bool check);
void	WndMain_UpdateMenu();
void	WndMain_UpdateMenuFilters(HMENU hMenu);
void	WndMain_CreateMRU();
void	WndMain_DestroyMRU();
BOOL	WndMain_UpdateMRU(WORD wId);
void	WndMain_AddMRUItem(LPSTR lpItem);
void	WndMain_ViewFilterPopup();
void	WndMain_ToggleViewFilter(int filt);
void	WndMain_UpdateToggleBand();
int		WndMain_RotForModifiers();

// WndMain_Status
void    WndMain_Status(const char *psz, int part);
void    WndMain_UpdateBrushStatusBar();
void	WndMain_UpdateGridStatusBar();
void	WndMain_CreateStatusBar(HWND hWnd);

// WndMain_Toolbar
enum { TOOLBAR_TOP, TOOLBAR_BOTTOM, TOOLBAR_LEFT, TOOLBAR_RIGHT };	// qecfgUI_t::ToolbarPos
int		WndMain_ToolbarPos();	// the preference, always one of the four
void	WndMain_CreateReBar(HWND hWnd, HINSTANCE hInst);
void	WndMain_SaveRebarPositions();
void	WndMain_RedrawRebar();
void	WndMain_ToggleToolbarBand(int id);	// show or hide one toolbar
void	WndMain_PackRebar();
void	WndMain_ResetToolbarOrder();

class WndMain {	// sooon
	WndMain();
	~WndMain() {};
};

void WndMain_PanelsTopmost(bool on);
int  WndMain_StatusHeight();	// 0 while the status bar is off
RECT WndMain_DockAreaScreen();	// what the toolbar and status bar leave for the views, on the screen
void WndMain_ToolbarMoved();	// the toolbar changed sides, or the status bar came or went: lay everything out again
bool WndMain_ToolbarTakesWheel(HWND under);	// the toolbar is too long for its side and the mouse is over it
void WndMain_UpdatePanelButtons();
void WndMain_PanelDockChanged();	// Preferences > Docked panels
bool WndMain_SeveralViews();

#endif