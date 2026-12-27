//==============================
//	WndMain_Menu.cpp
//==============================

#include "pre.h"
#include "qe3.h"
#include "Prefabs.h"
#include "UpdateCheck.h"
extern bool g_bBoxEntities, g_bAnimModels, g_bShowLights, g_bShowLightModels;
extern bool g_bShowFaceGrid;
extern bool g_bFenceAlpha;
extern bool g_bGraySelTex;
extern bool g_bGrayLight;
#include "WndMain.h"
#include "WndFiles.h"
#include "ObjExport.h"
#include "win_dlg.h"

#include "points.h"
#include "csg.h"
#include "mru.h"

#include "CameraView.h"
#include "TextureView.h"
#include "GridView.h"
#include "ZView.h"
#include "WndCamera.h"
#include "WndGrid.h"
#include "WndZChecker.h"
#include "WndEntity.h"
#include "WndTexture.h"
#include "WndConsole.h"
#include "Validate.h"
#include "QuickLight.h"
#include "TexImages.h"
#include "EntFilter.h"
#include "ArrayTool.h"
#include "Scatter.h"
#include "Bridge.h"
#include "Terrain.h"
#include "Curves.h"
#include "WndSurf.h"
#include "WndConfig.h"

#include "Command.h"
#include "map.h"
#include "select.h"
#include "Keys.h"
#include "transform.h"
#include "modify.h"

#include "Tool.h"
#include "ClipTool.h"
#include "GeoTool.h"
#include "PolyTool.h"
#include "BuildDlg.h"
#include "ImportBsp.h"
#include "WndLevel.h"
#include "Outliner.h"
#include "Groups.h"
#include "ExtCmd.h"


/*
==============================================================================

	MENUS

==============================================================================
*/

//#define	MAX_TEXTUREDIRS	128
//int		g_nTextureNumMenus;
//char	g_szTextureMenuNames[MAX_TEXTUREDIRS][64];

/*
==============
WndMain_Command

handle all WM_COMMAND messages here
==============
*/
LONG WINAPI WndMain_Command(
	HWND	hWnd,
	WPARAM	wParam,
	LPARAM	lParam
)
{
	HMENU hMenu = GetMenu(hWnd);

	if (EntFilter::Command(LOWORD(wParam)))
		return 0;
	if (Prefabs::IsCmd(LOWORD(wParam)))
	{
		Prefabs::MainMenuCommand(LOWORD(wParam));
		return 0;
	}
	if (Ext::Command(LOWORD(wParam)))
	{
		WndMain_UpdateMenu();
		return 0;	// a command registered through ExtCmd.h
	}
	if (WndMain_CustomToggleCmd(LOWORD(wParam)))
		return 0;	// a view or panel of the custom layout
	if (LOWORD(wParam) >= ID_WINDOW_PRESET0 && LOWORD(wParam) < ID_WINDOW_PRESET0 + 32)
	{
		WndMain_LoadLayout(LOWORD(wParam) - ID_WINDOW_PRESET0);
		return 0;
	}

	switch (LOWORD(wParam))
	{
	//===================================
	// File menu
	//===================================
	case ID_FILE_NEW:
		if (!ConfirmModified())
			return TRUE;
		{
			extern bool QE_LoadStartupMap();
			if (!QE_LoadStartupMap())
				g_map.New();
		}
		break;
	case ID_FILE_OPEN:
		if (!ConfirmModified())
			return TRUE;
		Dlg_MapOpen();
		break;
	case ID_MISC_BUILD:
		Build::Open();
		break;
	case ID_MISC_BUILDSETTINGS:
		Build::Open(false);
		break;
	case ID_FILE_SAVE:
		QE_SaveMap();
		break;
	case ID_FILE_SAVEAS:
		if (Dlg_MapSaveAs())
			QE_SaveMap();
		break;
	case ID_FILE_IMPORTMAP:	// sikk - Import Map Dialog
		Dlg_MapImport();
		break;
	case ID_FILE_IMPORTBSP:
		ImportBsp_Run();
		break;

	case ID_FILE_POINTFILE:
		if (g_qeglobals.d_nPointfileDisplayList)
			Pointfile_Clear();
		else
			Pointfile_Check();
		break;

	case ID_SELECTION_EXPORTMAP:	// sikk - Export Selection Dialog
		Dlg_MapExport();
		break;
	case ID_SELECTION_EXPORTOBJ:
		ObjExport_Dialog();
		break;

	case IDMRU + 1:
	case IDMRU + 2:
	case IDMRU + 3:
	case IDMRU + 4:
	case IDMRU + 5:
	case IDMRU + 6:
	case IDMRU + 7:
	case IDMRU + 8:
	case IDMRU + 9:
		WndMain_UpdateMRU(LOWORD(wParam) - IDMRU);
		break;

	case ID_FILE_EXIT:	// exit application
		if (!ConfirmModified())
			return TRUE;
		PostMessage(hWnd, WM_CLOSE, 0, 0L);
		break;




	//===================================
	// Edit menu
	//===================================
	case ID_EDIT_UNDO:
		g_cmdQueue.Undo();
		break;
	case ID_EDIT_REDO:
		g_cmdQueue.Redo();
		break;

	// lunaran cut/copy/paste need to work in entity edit fields and console
	case ID_EDIT_CUT:
		if (!g_wndEntity->TryCut())
			g_map.Cut();
		break;
	case ID_EDIT_COPY:
		if (g_wndEntity->TryCopy()) break;
		if (g_wndConsole->TryCopy()) break;
		g_map.Copy();
		break;
	case ID_EDIT_PASTE:
		if (!g_wndEntity->TryPaste())
			g_map.Paste();
		break;

	case ID_EDIT_FINDBRUSH:
		DoFindBrush();
		break;

	case ID_EDIT_MAPINFO:	// sikk - Map Info Dialog
		DoMapInfo();
		break;
	case ID_EDIT_ENTITYINFO:	// was the Entity Info dialog (docked: WndMain_CustomToggleCmd)
		g_wndOutliner->Toggle();
		break;

	case ID_EDIT_PREFERENCES:	// sikk - Preferences Dialog
		//DoPreferences();
		DoConfigWindow();
		break;




	//===================================
	// View menu
	//===================================
	case ID_VIEW_TOOLBAR_RESET:
		WndMain_ResetToolbarOrder();
		break;
	case ID_VIEW_TOOLBAR_SELSETSBAND:
		WndMain_ToggleToolbarBand(14);
		break;
	case ID_VIEW_TOOLBAR_FILEBAND:
	case ID_VIEW_TOOLBAR_EDITBAND:
	case ID_VIEW_TOOLBAR_WINDOWBAND:
	case ID_VIEW_TOOLBAR_EDIT2BAND:
	case ID_VIEW_TOOLBAR_SELECTBAND:
	case ID_VIEW_TOOLBAR_CSGBAND:
	case ID_VIEW_TOOLBAR_MODEBAND:
	case ID_VIEW_TOOLBAR_ENTITYBAND:
	case ID_VIEW_TOOLBAR_BRUSHBAND:
	case ID_VIEW_TOOLBAR_TEXTUREBAND:
	case ID_VIEW_TOOLBAR_VIEWBAND:
	case ID_VIEW_TOOLBAR_MISCBAND:
	case ID_VIEW_TOOLBAR_TOGGLEBAND:
	case ID_VIEW_TOOLBAR_LIGHTBAND:
	{
		WndMain_ToggleToolbarBand(LOWORD(wParam) - ID_VIEW_TOOLBAR_FILEBAND);
		break;
	}
	case ID_VIEW_STATUSBAR:
		if (IsWindowVisible(g_hwndStatus))
			DestroyWindow(g_hwndStatus);
		else
		{
			WndMain_CreateStatusBar(g_hwndMain);
			WndMain_UpdateGridStatusBar();
			WndMain_UpdateBrushStatusBar();
		}
		WndMain_ToolbarMoved();	// the views, or a toolbar at the bottom, take or give the room
		break;

	case ID_VIEW_SHOWAXIS:	// sikk - Show Axis
		g_cfgUI.ShowAxis ^= true;
		WndMain_UpdateWindows(W_XY | W_CAMERA);
		break;
	case ID_VIEW_SHOWBLOCKS:
		g_cfgUI.ShowBlocks ^= true;
		WndMain_UpdateWindows(W_XY);
		break;
	case ID_VIEW_SHOWCAMERAGRID:	// sikk - Camera Grid
		g_cfgUI.ShowCameraGrid ^= true;
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_VIEW_SHOWCOORDINATES:
		g_cfgUI.ShowCoordinates ^= true;
		WndMain_UpdateWindows(W_XY | W_Z);
		break;
	case ID_VIEW_SHOWLIGHTRADIUS:	// sikk - Show Light Radius
		g_cfgUI.ShowLightRadius ^= true;
		WndMain_UpdateWindows(W_XY | W_CAMERA);
		break;
	case ID_VIEW_SHOWMAPBOUNDARY:	// sikk - Show Map Boundary Box
		g_cfgUI.ShowMapBoundary ^= true;
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_VIEW_SHOWNAMES:
		g_cfgUI.ShowNames ^= true;
		WndMain_UpdateWindows(W_XY | W_CAMERA);
		break;
	case ID_VIEW_SHOWSIZEINFO:
		g_cfgUI.ShowSizeInfo ^= true;
		WndMain_UpdateWindows(W_XY | W_CAMERA);
		break;
	case ID_VIEW_SHOWWORKZONE:
		g_cfgUI.ShowWorkzone ^= true;
		WndMain_UpdateWindows(W_XY);
		break;
	case ID_VIEW_SHOWANGLES:
		g_cfgUI.ShowAngles ^= true;
		WndMain_UpdateWindows(W_XY | W_CAMERA);
		break;
	case ID_VIEW_SHOWGROUPNAMES:
		g_cfgUI.ShowGroupNames ^= true;
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_VIEW_SHOWNOTES:
		g_cfgUI.ShowNotes ^= true;
		WndMain_UpdateWindows(W_XY | W_CAMERA);
		break;
	case ID_VIEW_SHOWGROUPWIRE:
		g_cfgUI.ShowGroupWire ^= true;
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_VIEW_SHOWMONSTERHULLS:
		g_cfgUI.ShowMonsterHulls ^= true;
		WndMain_UpdateWindows(W_XY | W_CAMERA);
		break;
	case ID_GENERATE_BRIDGE:
		Bridge::Open(true);
		break;
	case ID_ARRAY_BRIDGE:
		Bridge::Open();
		break;
	case ID_ARRAY_SCATTER:
		Scatter::Open();
		break;
	case ID_SELECTION_ARRAY:
		if (Selection::g_selMode == sel_brush && Selection::HasBrushes())
			ArrayTool::Open();
		break;
	case ID_SELECTION_GROUP:
		Groups::GroupSelected();
		break;
	case ID_SELECTION_UNGROUP:
		Groups::UngroupSelected();
		break;
	case ID_SELECTION_MERGEGROUPS:
		Groups::MergeSelected();
		break;
	case ID_SELECTION_RENAMEGROUPS:
		Groups::RenameSelected();
		break;

	case ID_TARGETLINES_ALL:
		g_cfgUI.PathlineMode = TargetGraph::tgm_all;
		WndMain_UpdateWindows(W_XY | W_CAMERA | W_TARGETGRAPH);
		break;
	case ID_TARGETLINES_SEL:
		g_cfgUI.PathlineMode = TargetGraph::tgm_selected;
		WndMain_UpdateWindows(W_XY | W_CAMERA | W_TARGETGRAPH);
		break;
	case ID_TARGETLINES_SELPATH:
		g_cfgUI.PathlineMode = TargetGraph::tgm_selected_path;
		WndMain_UpdateWindows(W_XY | W_CAMERA | W_TARGETGRAPH);
		break;
	case ID_TARGETLINES_NONE:
		g_cfgUI.PathlineMode = TargetGraph::tgm_none;
		WndMain_UpdateWindows(W_XY | W_CAMERA | W_TARGETGRAPH);
		break;

	case ID_VIEW_SHOWCLIP:
		WndMain_ToggleViewFilter(BFL_CLIP);
		break;
	case ID_VIEW_SHOWPOINTENTS:
		WndMain_ToggleViewFilter(EFL_POINTENTITY);
		break;
	case ID_VIEW_SHOWBRUSHENTS:
		WndMain_ToggleViewFilter(EFL_BRUSHENTITY);
		break;
	case ID_VIEW_SHOWFUNCWALL:
		WndMain_ToggleViewFilter(EFL_FUNCWALL);
		break;
	case ID_VIEW_SHOWLIGHTS:
		WndMain_ToggleViewFilter(EFL_LIGHT);
		break;
	case ID_VIEW_SHOWSKY:
		WndMain_ToggleViewFilter(BFL_SKY);
		break;
	case ID_VIEW_SHOWWATER:
		WndMain_ToggleViewFilter(BFL_LIQUID);
		break;
	case ID_VIEW_SHOWWORLD:
		WndMain_ToggleViewFilter(EFL_WORLDSPAWN);
		break;
	case ID_VIEW_SHOWSKIP:
		WndMain_ToggleViewFilter(BFL_SKIP);
		break;
	case ID_VIEW_SHOWHINT:
		WndMain_ToggleViewFilter(BFL_HINT);
		break;
	case ID_VIEW_SHOWDETAIL:
		WndMain_ToggleViewFilter(EFL_DETAIL);
		break;
	case ID_VIEW_SHOWMONSTERS:
		WndMain_ToggleViewFilter(EFL_MONSTER);
		break;
	case ID_VIEW_SHOWPLAYERSTARTS:
		WndMain_ToggleViewFilter(EFL_PLAYERSTART);
		break;
	case ID_VIEW_SHOWTRIGGERS:
		WndMain_ToggleViewFilter(EFL_TRIGGER);
		break;

	// Toggle Band: the same view filters, as on/off buttons
	case ID_TOGGLE_HIDETRIGGERS:
		WndMain_ToggleViewFilter(EFL_TRIGGER);
		break;
	case ID_TOGGLE_HIDECLIP:
		WndMain_ToggleViewFilter(BFL_CLIP);
		break;
	case ID_TOGGLE_HIDEHINT:
		WndMain_ToggleViewFilter(BFL_HINT);
		break;
	case ID_TOGGLE_HIDEDETAIL:
		WndMain_ToggleViewFilter(EFL_DETAIL);
		break;
	case ID_TOGGLE_SHOWSKIP:	// skip faces drawn and clickable in 3D while the filter is off
		WndMain_ToggleViewFilter(BFL_SKIP);
		break;

	case ID_VIEW_FILTER_POPUP:
		WndMain_ViewFilterPopup();
		break;

	/*
	"all" all flags 0
	"all singleplayer" none of !e, !m, or !h
	"easy only" not !e
	"normal only" not !m
	"hard only" not !h
	"deathmatch only" not !dm
	*/

	case ID_FILTER_SHOWALLSKILLS:
		g_cfgUI.ViewFilter -= g_cfgUI.ViewFilter & (EFL_EASY | EFL_MEDIUM | EFL_HARD | EFL_DEATHMATCH);
		WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH | W_ENTITY);
		break;
	case ID_FILTER_SHOWEASYSKILL:
		g_cfgUI.ViewFilter -= g_cfgUI.ViewFilter & (EFL_EASY | EFL_MEDIUM | EFL_HARD | EFL_DEATHMATCH);
		g_cfgUI.ViewFilter |= EFL_EASY;
		WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH | W_ENTITY);
		break;
	case ID_FILTER_SHOWMEDIUMSKILL:
		g_cfgUI.ViewFilter -= g_cfgUI.ViewFilter & (EFL_EASY | EFL_MEDIUM | EFL_HARD | EFL_DEATHMATCH);
		g_cfgUI.ViewFilter |= EFL_MEDIUM;
		WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH | W_ENTITY);
		break;
	case ID_FILTER_SHOWHARDSKILL:
		g_cfgUI.ViewFilter -= g_cfgUI.ViewFilter & (EFL_EASY | EFL_MEDIUM | EFL_HARD | EFL_DEATHMATCH);
		g_cfgUI.ViewFilter |= EFL_HARD;
		WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH | W_ENTITY);
		break;
	case ID_FILTER_SHOWDEATHMATCH:
		g_cfgUI.ViewFilter -= g_cfgUI.ViewFilter & (EFL_EASY | EFL_MEDIUM | EFL_HARD | EFL_DEATHMATCH);
		g_cfgUI.ViewFilter |= EFL_DEATHMATCH;
		WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH | W_ENTITY);
		break;


	case ID_VIEW_CAMERA:	// sikk - Toggle Camera View
		if (WndMain_Layout() == LAYOUT_C)
			WndMain_ShowView(0);
		else
			g_wndCamera->Toggle();
		break;

	case ID_VIEW_ENTITY:
		if (WndMain_Layout() == LAYOUT_C)
			WndMain_ShowSideTab(SIDE_ENTITIES, true);
		else
			g_wndEntity->Toggle();
		break;
	case ID_VIEW_LEVEL:
		if (WndMain_Layout() != LAYOUT_C)
			WndLevel_ShowFloating();
		else	// in the side panel layout it's always there: L folds it away and back
			WndMain_FoldLayers(!WndMain_LayersFolded());
		break;
	case ID_VIEW_FOG:
		g_cfgUI.FogOn = !g_cfgUI.FogOn;
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_VIEW_GAMEVIEW:
		g_bGameView = !g_bGameView;
		WndMain_UpdateToggleBand();
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_VIEW_SHOWLIGHTMARKERS:
		g_bShowLights = !g_bShowLights;
		Sys_RegistrySaveInfo("ShowLights", &g_bShowLights, sizeof(g_bShowLights));
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_VIEW_SHOWLIGHTMODELS:
		g_bShowLightModels = !g_bShowLightModels;
		Sys_RegistrySaveInfo("ShowLightModels", &g_bShowLightModels, sizeof(g_bShowLightModels));
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_VIEW_ANIMMODELS:
		g_bAnimModels = !g_bAnimModels;
		Sys_RegistrySaveInfo("AnimModels", &g_bAnimModels, sizeof(g_bAnimModels));
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_VIEW_ANIMTEX:
		Textures::animate = !Textures::animate;
		Sys_RegistrySaveInfo("AnimTextures", &Textures::animate, sizeof(Textures::animate));
		WndMain_UpdateWindows(W_CAMERA | W_TEXTURE);
		break;
	case ID_VIEW_SHOWBOXES:
		g_bBoxEntities = !g_bBoxEntities;
		Sys_RegistrySaveInfo("BoxEntities", &g_bBoxEntities, sizeof(g_bBoxEntities));
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_VIEW_LIGHTPREVIEW:
	{	// Enhanced 3D Lighting: the light preview, shadows and contrast from Prefs, on or off
		g_cfgUI.EnhancedLighting = !g_cfgUI.EnhancedLighting;
		if (g_cfgUI.EnhancedLighting && g_cfgUI.LightPreview <= 0)
			g_cfgUI.LightPreview = 100;	// the preview slider was Off: switching it on should show something
		if (g_cfgUI.EnhancedLighting)
			QuickLight::enabled = false;	// the two lightings exclude each other
		g_qeconfig.Save();
		WndMain_UpdateMenuFilters(GetMenu(g_hwndMain));
		WndMain_UpdateToggleBand();
		WndMain_UpdateWindows(W_CAMERA);
		break;
	}
	case ID_VIEW_FENCEALPHA:
		g_bFenceAlpha = !g_bFenceAlpha;
		Sys_RegistrySaveInfo("FenceAlpha", &g_bFenceAlpha, sizeof(g_bFenceAlpha));
		WndMain_UpdateMenuFilters(GetMenu(g_hwndMain));
		WndMain_UpdateWindows(W_CAMERA | W_TEXTURE);	// the texture browser cuts fences out too
		break;
	case ID_VIEW_TEXIMAGES:
		TexImages::enabled = !TexImages::enabled;
		if (TexImages::enabled)
			TexImages::Rescan();
		Sys_RegistrySaveInfo("ExternalTextures", &TexImages::enabled, sizeof(TexImages::enabled));
		WndMain_UpdateMenuFilters(GetMenu(g_hwndMain));
		WndMain_UpdateWindows(W_CAMERA | W_TEXTURE | W_SURF);
		break;
	case ID_VIEW_GRAYLIGHT:
		g_bGrayLight = !g_bGrayLight;
		Sys_RegistrySaveInfo("GrayLight", &g_bGrayLight, sizeof(g_bGrayLight));
		g_map.BuildBrushData();	// face shades are cached
		WndMain_UpdateMenuFilters(GetMenu(g_hwndMain));
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_VIEW_GRAYSELTEX:
		g_bGraySelTex = !g_bGraySelTex;
		Sys_RegistrySaveInfo("GraySelTex", &g_bGraySelTex, sizeof(g_bGraySelTex));
		WndMain_UpdateMenuFilters(GetMenu(g_hwndMain));
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_GENERATE_TERRAIN:
		Terrain::Open();
		break;
	case ID_GENERATE_PIPE:
		Curves::Open();
		break;
	case ID_VIEW_HIDEOCCLUDED:
		g_cfgUI.HideOccluded = !g_cfgUI.HideOccluded;
		WndMain_UpdateMenuFilters(GetMenu(g_hwndMain));
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_GRID_FACES:
	case ID_VIEW_SHOWFACEGRID:
		g_bShowFaceGrid = !g_bShowFaceGrid;
		Sys_RegistrySaveInfo("ShowFaceGrid", &g_bShowFaceGrid, sizeof(g_bShowFaceGrid));
		WndMain_UpdateMenuFilters(GetMenu(g_hwndMain));
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_VIEW_CONSOLE:
		WndMain_ToggleConsole();
		break;
	case ID_VIEW_TEXTURE:
		if (WndMain_Layout() == LAYOUT_C)
		{
			WndMain_ShowSideTab(SIDE_TEXTURES, false);
			g_wndTexture->Focus();
		}
		else
			WndMain_ToggleTexFloat();
		break;

	case ID_VIEW_TOGGLE_XY:
		if (WndMain_Layout() == LAYOUT_C)
			WndMain_ShowView(1);
		else
			g_wndGrid[0]->Toggle();
		break;
	case ID_VIEW_TOGGLE_XZ:
		if (WndMain_Layout() == LAYOUT_C)
			WndMain_ShowView(2);
		else
			g_wndGrid[2]->Toggle();
		break;
	case ID_VIEW_TOGGLE_YZ:
		if (WndMain_Layout() == LAYOUT_C)
			WndMain_ShowView(3);
		else
			g_wndGrid[1]->Toggle();
		break;
	case ID_VIEW_TOGGLE_Z:
		WndMain_ToggleZ();
		break;

	case ID_VIEW_CENTER:
		g_vCamera.LevelView();
		WndMain_UpdateWindows(W_XY|W_CAMERA);
		break;
	case ID_VIEW_UPFLOOR:
		g_vCamera.ChangeFloor(true);
		WndMain_UpdateWindows(W_SCENE);
		break;
	case ID_VIEW_DOWNFLOOR:
		g_vCamera.ChangeFloor(false);
		WndMain_UpdateWindows(W_SCENE);
		break;

	case ID_VIEW_CENTERONSELECTION:
		if (Selection::HasBrushes())
		{
			for (int i = 0; i < 4; i++)
				g_vGrid[i].PositionView();
			g_vCamera.PositionCenter();
			g_vZ.PositionCenter();
			WndMain_UpdateWindows(W_SCENE);
		}
		break;

	case ID_VIEW_FRAME:
		Modify::FrameViews();
		break;

	case ID_VIEW_NEXTVIEW:
		WndMain_CyclePane();
		break;
	case ID_VIEW_SWAPGRIDCAM:
		WndMain_SwapGridCam();
		WndMain_UpdateWindows(W_XY | W_CAMERA);
		break;

	// lunaran TODO: 3-grid mode should keep all views synchronized
	case ID_VIEW_100:
		g_vGrid[0].ResetZoom();
		WndMain_UpdateWindows(W_XY);
		break;
	case ID_VIEW_ZOOMIN:
		g_vGrid[0].ZoomIn();
		WndMain_UpdateWindows(W_XY);
		break;
	case ID_VIEW_ZOOMOUT:
		g_vGrid[0].ZoomOut();
		WndMain_UpdateWindows(W_XY);
		break;

	case ID_VIEW_Z100:
		g_vZ.ResetScale();
		WndMain_UpdateWindows(W_Z);
		break;
	case ID_VIEW_ZZOOMIN:
		g_vZ.ScaleUp();
		WndMain_UpdateWindows(W_Z);
		break;
	case ID_VIEW_ZZOOMOUT:
		g_vZ.ScaleDown();
		WndMain_UpdateWindows(W_Z);
		break;

	case ID_VIEW_CAMSPEED:	// sikk - Camera Speed Trackbar in toolbar
		DoCamSpeed();
		break;

		// sikk---> Cubic Clipping
	case ID_VIEW_CUBICCLIP:
		g_cfgEditor.CubicClip ^= true;
		WndMain_UpdateGridStatusBar();
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_VIEW_CUBICCLIPNEARER:
		g_cfgEditor.CubicScale = max((int)g_cfgEditor.CubicScale - 1, 1);
		WndMain_UpdateGridStatusBar();
		WndMain_UpdateWindows(W_CAMERA);
		break;

	case ID_VIEW_CUBICCLIPFARTHER:
		g_cfgEditor.CubicScale = min((int)g_cfgEditor.CubicScale + 1, 64);
		WndMain_UpdateGridStatusBar();
		WndMain_UpdateWindows(W_CAMERA);
		break;
		// <---sikk



	case ID_VIEW_HIDESHOW_HIDESELECTED:
		Modify::HideSelected();
		Selection::DeselectAll();
		break;
	case ID_VIEW_HIDESHOW_HIDEUNSELECTED:
		Modify::HideUnselected();
		Selection::DeselectAll();
		break;
	case ID_VIEW_ISOLATE:
		Modify::ToggleIsolate();
		break;
	case ID_VIEW_HIDESHOW_SHOWHIDDEN:
		Modify::ShowHidden();
		break;


	//===================================
	// Tools/Operations
	//===================================
	case ID_NUDGE_UP:
	case ID_NUDGE_DOWN:
	case ID_NUDGE_LEFT:
	case ID_NUDGE_RIGHT:
	{
		// translateAccelerator helpfully destroys both the message and record of the message's intended window
		// so NUDGEs directed at a certain window systemically cannot get there :(
		HWND dstHwnd = GetFocus();
		if (dstHwnd != g_hwndGrid[0] &&
			dstHwnd != g_hwndGrid[1] &&
			dstHwnd != g_hwndGrid[2] &&
			dstHwnd != g_hwndGrid[3] &&
			dstHwnd != g_hwndZ)
			dstHwnd = g_hwndCamera;
		SendMessage(dstHwnd, WM_COMMAND, wParam, lParam);
	}
	break;

	case ID_SELECTION_DRAGEDGES:
		GeoTool::ToggleMode(GeoTool::GT_EDGE);
		WndMain_UpdateWindows(W_XY | W_CAMERA);
		break;
	case ID_SELECTION_DRAGVERTICES:
		GeoTool::ToggleMode(GeoTool::GT_VERTEX);
		WndMain_UpdateWindows(W_XY | W_CAMERA);
		break;
	case ID_SELECTION_DRAGFACES:
		GeoTool::ToggleMode(GeoTool::GT_FACE);
		WndMain_UpdateWindows(W_XY | W_CAMERA);
		break;

	case ID_SELECTION_DESELECT:
		if (!Tool::HotTool())
		{
			Tool *mt = Tool::ModalTool();
			if (mt)
			{
				delete mt;
				WndMain_UpdateWindows(W_SCENE);
			}
			else
				Selection::DeselectAll();
		}
		break;
	case ID_SELECTION_DELETE:
		Modify::Delete();
		break;
	case ID_PRIMITIVES_TELEPORTER:
		Modify::InsertTeleporter();
		break;
	case ID_GENERATE_JUMPPAD:
		Modify::InsertJumppad();
		break;
	case ID_GENERATE_WEAPONPAD:
		Modify::InsertWeaponSpawnpad();
		break;
	case ID_GENERATE_DOOR:
		Modify::InsertDoor();
		break;
	case ID_GENERATE_BUTTONDOOR:
		Modify::InsertButtonDoor();
		break;
	case ID_GENERATE_SECRETDOOR:
		Modify::InsertSecretDoor();
		break;
	case ID_GENERATE_LIFT:
		Modify::InsertLift();
		break;
	case ID_GENERATE_MOVINGPLAT:
		Modify::InsertMovingPlatform();
		break;
	case ID_SELECTION_DROPLIFT:
		Selection::DropLift();
		WndMain_UpdateWindows(W_SCENE | W_ENTITY);
		break;
	case ID_SELECTION_DROPTOFLOOR:
		Selection::DropToFloor();
		WndMain_UpdateWindows(W_SCENE);
		break;

	case ID_SELECTION_FLIPX:
		Transform_FlipAxis(vec3(1, 0, 0));
		break;
	case ID_SELECTION_FLIPY:
		Transform_FlipAxis(vec3(0, 1, 0));
		break;
	case ID_SELECTION_FLIPZ:
		Transform_FlipAxis(vec3(0, 0, 1));
		break;

	case ID_SELECTION_ROTATEX:
		Transform_RotateAxis(0, WndMain_RotForModifiers(), false);
		break;
	case ID_SELECTION_ROTATEY:
		Transform_RotateAxis(1, WndMain_RotForModifiers(), false);
		break;
	case ID_SELECTION_ROTATEZ:
		Transform_RotateAxis(2, WndMain_RotForModifiers(), false);
		break;
	case ID_SELECTION_ARBITRARYROTATION:
		DoRotate();
		break;

	case ID_SELECTION_SCALE:	// sikk - Brush Scaling Dialog
		DoScale();
		break;

	case ID_CONVERT_TRIGGER:
		Modify::ConvertTexture("trigger");
		break;
	case ID_CONVERT_CLIP:
		Modify::ConvertTexture("clip");
		break;
	case ID_CONVERT_HINT:
		Modify::ConvertTexture("hint");
		break;
	case ID_CONVERT_SKIP:
		Modify::ConvertTexture("skip");
		break;
	case ID_CONVERT_DETAIL:
		Modify::ConvertEntity("func_detail");
		break;
	case ID_CONVERT_GROUP:
		Modify::ConvertEntity("func_group");
		break;
	case ID_CONVERT_WORLD:
		Modify::ConvertEntity("worldspawn");
		break;
	case ID_SELECTION_CSGHOLLOW:
		CSG::Hollow();
		break;
	case ID_SELECTION_CSGSUBTRACT:
		CSG::Subtract();
		break;
	case ID_SELECTION_CSGMERGE:
		CSG::Merge();
		break;

	case ID_TOOLS_SETENTITYKEYS:
		DoSetKeyValues();
		break;

	case ID_SELECTION_CLIPPER:
		if (Selection::g_selMode != sel_brush)
		{
			Selection::DeselectAllFaces();
			Selection::g_selMode = sel_brush;
			WndMain_UpdateWindows(W_XY | W_CAMERA);
		}
		if (dynamic_cast<ClipTool*>(Tool::stack.back()))
			delete Tool::stack.back();
		else
			new ClipTool();
		break;

	case ID_TOOLS_DRAWBRUSHESTOOL:
		if (dynamic_cast<PolyTool*>(Tool::stack.back()))
			delete Tool::stack.back();
		else
			new PolyTool();
		break;

	case ID_SELECTION_CONNECT:
		Modify::ConnectEntities();
		break;
	case ID_SELECTION_SNAPTOGRID:
		Modify::SnapToGrid();
		break;
	case ID_SELECTION_CSGHOLLOWNOOVERLAP:
		CSG::Hollow(true);
		break;
	case ID_SELECTION_CSGROOM:
		CSG::MakeRoom();
		break;
	case ID_SELECTION_CSGINTERSECT:
		CSG::Intersect();
		break;
	case ID_EDIT_PASTEATPOINTER:
		if (!g_wndEntity->TryPaste())
			Modify::PasteAtPointer();
		break;
	case ID_SELECTION_UNGROUPENTITY:
		Modify::Ungroup();
		break;
	case ID_SELECTION_INSERTBRUSH:	// sikk - Insert Brush into Entity
		Modify::InsertBrush();
		break;

	case ID_BRUSH_CYLINDER:
		DoSides(0);
		break;
	case ID_BRUSH_CONE:
		DoSides(1);
		break;
	case ID_BRUSH_SPHERE:
		DoSides(2);
		break;
	case ID_BRUSH_ROCK:
		DoSides(3);
		break;
	case ID_BRUSH_ICOSAHEDRON:
		DoSides(4);
		break;
	case ID_TEXTURES_AUTOSKIP:
		Modify::AutoSkip();
		break;
	case ID_PRIMITIVES_CZGCYLINDER1:
		Modify::MakeCzgCylinder(1);
		break;
	case ID_PRIMITIVES_CZGCYLINDER2:
		Modify::MakeCzgCylinder(2);
		break;

	/*
	//===================================
	// BSP menu
	//===================================
	case CMD_BSPCOMMAND:
	case CMD_BSPCOMMAND + 1:
	case CMD_BSPCOMMAND + 2:
	case CMD_BSPCOMMAND + 3:
	case CMD_BSPCOMMAND + 4:
	case CMD_BSPCOMMAND + 5:
	case CMD_BSPCOMMAND + 6:
	case CMD_BSPCOMMAND + 7:
	case CMD_BSPCOMMAND + 8:
	case CMD_BSPCOMMAND + 9:
	case CMD_BSPCOMMAND + 10:
	case CMD_BSPCOMMAND + 11:
	case CMD_BSPCOMMAND + 12:
	case CMD_BSPCOMMAND + 13:
	case CMD_BSPCOMMAND + 14:
	case CMD_BSPCOMMAND + 15:
	case CMD_BSPCOMMAND + 16:
	case CMD_BSPCOMMAND + 17:
	case CMD_BSPCOMMAND + 18:
	case CMD_BSPCOMMAND + 19:
	case CMD_BSPCOMMAND + 20:
	case CMD_BSPCOMMAND + 21:
	case CMD_BSPCOMMAND + 22:
	case CMD_BSPCOMMAND + 23:
	case CMD_BSPCOMMAND + 24:
	case CMD_BSPCOMMAND + 25:
	case CMD_BSPCOMMAND + 26:
	case CMD_BSPCOMMAND + 27:
	case CMD_BSPCOMMAND + 28:
	case CMD_BSPCOMMAND + 29:
	case CMD_BSPCOMMAND + 30:
	case CMD_BSPCOMMAND + 31:
		RunBsp(g_szBSP_Commands[LOWORD(wParam - CMD_BSPCOMMAND)]);
		break;
	*/

	//===================================
	// Grid Menu
	//===================================
	case ID_GRID_INCREASE:
	case ID_GRID_DECREASE:
	{	// one step along the sizes below
		static const float steps[] = { 0.125f, 0.25f, 0.5f, 1, 2, 4, 8, 16, 32, 64, 128, 256 };
		static const int ids[] = { ID_GRID_0125, ID_GRID_025, ID_GRID_05, ID_GRID_1, ID_GRID_2, ID_GRID_4, ID_GRID_8, ID_GRID_16, ID_GRID_32, ID_GRID_64, ID_GRID_128, ID_GRID_256 };
		const float want = LOWORD(wParam) == ID_GRID_INCREASE ? g_qeglobals.d_nGridSize * 2 : g_qeglobals.d_nGridSize / 2;
		for (int i = 0; i < 12; i++)
			if (steps[i] == want)
				SendMessage(g_hwndMain, WM_COMMAND, ids[i], 0);
		break;
	}
	case ID_GRID_0125:
	case ID_GRID_025:
	case ID_GRID_05:
	case ID_GRID_1:
	case ID_GRID_2:
	case ID_GRID_4:
	case ID_GRID_8:
	case ID_GRID_16:
	case ID_GRID_32:
	case ID_GRID_64:
	case ID_GRID_128:
	case ID_GRID_256:
		CheckMenuItem(hMenu, ID_GRID_0125, MF_UNCHECKED);
		CheckMenuItem(hMenu, ID_GRID_025, MF_UNCHECKED);
		CheckMenuItem(hMenu, ID_GRID_05, MF_UNCHECKED);
		CheckMenuItem(hMenu, ID_GRID_1, MF_UNCHECKED);
		CheckMenuItem(hMenu, ID_GRID_2, MF_UNCHECKED);
		CheckMenuItem(hMenu, ID_GRID_4, MF_UNCHECKED);
		CheckMenuItem(hMenu, ID_GRID_8, MF_UNCHECKED);
		CheckMenuItem(hMenu, ID_GRID_16, MF_UNCHECKED);
		CheckMenuItem(hMenu, ID_GRID_32, MF_UNCHECKED);
		CheckMenuItem(hMenu, ID_GRID_64, MF_UNCHECKED);
		CheckMenuItem(hMenu, ID_GRID_128, MF_UNCHECKED);
		CheckMenuItem(hMenu, ID_GRID_256, MF_UNCHECKED);

		switch (LOWORD(wParam))
		{
		case ID_GRID_0125:	g_qeglobals.d_nGridSize = 0.125f;	break;
		case ID_GRID_025:	g_qeglobals.d_nGridSize = 0.25f;	break;
		case ID_GRID_05:	g_qeglobals.d_nGridSize = 0.5f;	break;
		case ID_GRID_1:		g_qeglobals.d_nGridSize = 1;	break;
		case ID_GRID_2:		g_qeglobals.d_nGridSize = 2;	break;
		case ID_GRID_4:		g_qeglobals.d_nGridSize = 4;	break;
		case ID_GRID_8:		g_qeglobals.d_nGridSize = 8;	break;
		case ID_GRID_16:	g_qeglobals.d_nGridSize = 16;	break;
		case ID_GRID_32:	g_qeglobals.d_nGridSize = 32;	break;
		case ID_GRID_64:	g_qeglobals.d_nGridSize = 64;	break;
		case ID_GRID_128:	g_qeglobals.d_nGridSize = 128;	break;
		case ID_GRID_256:	g_qeglobals.d_nGridSize = 256;	break;
		}

		if (g_qeglobals.d_nGridSize < 1)
			g_fineGeometry = true;	// this map now keeps corners on eighths
		g_cfgUI.GridSize = g_qeglobals.d_nGridSize;
		CheckMenuItem(hMenu, LOWORD(wParam), MF_CHECKED);
		WndMain_UpdateWindows(W_XY | W_Z | W_CAMERA);
		WndMain_UpdateGridStatusBar();
		break;

	case ID_GRID_TOGGLE:	// sikk - Gridd Toggle
		g_qeglobals.d_bShowGrid ^= true;
		g_cfgUI.ShowGrid = g_qeglobals.d_bShowGrid;
		//PostMessage(g_hwndGrid[0], WM_PAINT, 0, 0);
		WndMain_UpdateWindows(W_Z | W_XY | W_CAMERA);
		break;

	case ID_GRID_SNAPTOGRID:
		g_qeglobals.bGridSnap ^= true;
		g_cfgUI.SnapToGrid = g_qeglobals.bGridSnap;
		WndMain_UpdateGridStatusBar();
		break;


	//===================================
	// Texture menu
	// more in texturetool.cpp
	//===================================
	case ID_TEXTURES_INSPECTOR:
		if (WndMain_Layout() == LAYOUT_C)
			WndMain_ShowSideTab(SIDE_SURFACES, false);
		else
			WndSurf_Create();
		break;

	case ID_DRAWMODE_WIREFRAME:
		g_cfgUI.DrawMode = CD_WIRE;
		Textures::SetDrawMode(CD_WIRE);
		g_map.BuildBrushData();
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_DRAWMODE_FLATSHADE:
		g_cfgUI.DrawMode = CD_FLAT;
		Textures::SetDrawMode(CD_FLAT);
		g_map.BuildBrushData();
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_DRAWMODE_GRAYBOX:
		g_cfgUI.DrawMode = CD_GRAYBOX;
		Textures::SetDrawMode(CD_GRAYBOX);
		g_map.BuildBrushData();
		WndMain_UpdateWindows(W_CAMERA);
		break;
	case ID_DRAWMODE_TEXTURED:
		g_cfgUI.DrawMode = CD_TEXTURED;
		Textures::SetDrawMode(CD_TEXTURED);
		g_map.BuildBrushData();
		WndMain_UpdateWindows(W_CAMERA);
		break;


	//===================================
	// Misc menu
	//===================================
	case ID_MISC_COMPILEONLY:
	case ID_FILE_QUICKLIGHT:
		QuickLight::Run();
		break;
	case ID_VIEW_QUICKLIGHT:
		QuickLight::Toggle();
		WndMain_UpdateMenuFilters(GetMenu(g_hwndMain));
		WndMain_UpdateToggleBand();
		break;
	case ID_FILE_CHECKMAP:
		Validate::CheckMap();
		break;

	case ID_MISC_NEXTLEAKSPOT:
		Pointfile_Next();
		break;
	case ID_MISC_PREVIOUSLEAKSPOT:
		Pointfile_Prev();
		break;

	case ID_MISC_SELECTENTITYCOLOR:
		g_wndEntity->SelectEntityColor();
		break;

	//===================================
	// Region menu
	//===================================
	case ID_REGION_OFF:
		g_map.RegionOff();
		break;

	case ID_REGION_SETXY:
		g_map.RegionXY();
		break;
		// sikk---> Multiple Orthographic Views
	case ID_REGION_SETXZ:
		g_map.RegionXZ();
		break;
	case ID_REGION_SETYZ:
		g_map.RegionYZ();
		break;
		// <---sikk
	case ID_REGION_SETTALLBRUSH:
		g_map.RegionTallBrush();
		break;
	case ID_REGION_SETBRUSH:
		g_map.RegionBrush();
		break;
	case ID_REGION_SETSELECTION:
		g_map.RegionSelectedBrushes();
		break;
	case ID_REGION_COMPILE:
		g_map.regionCompile ^= true;
		if (!g_map.regionCompile)
			Log::Print("Compile Region Only is off: Build compiles the whole map.\n");
		else if (g_map.regionActive)
			Log::Print("Compile Region Only is on: Build compiles just the region, as <map name>_region.bsp.\n");
		else
			Log::Print("Compile Region Only is on. No region is set yet, so Build still compiles the whole map.\n");
		break;


	//===================================
	// Window menu
	//===================================
	case ID_WINDOW_VIEWPORTA:
		WndMain_DefaultLayout(LAYOUT_A);
		break;
	case ID_WINDOW_VIEWPORTC:
		WndMain_DefaultLayout(LAYOUT_C);
		break;
	case ID_WINDOW_VIEWPORTB:
		WndMain_DefaultLayout(LAYOUT_B);
		break;
	case ID_WINDOW_SPLITPANES:
		WndMain_SplitLayout();
		break;
	case ID_WINDOW_SAVELAYOUT:
		WndMain_SaveLayoutAs();
		break;
	case ID_WINDOW_EDITLAYOUTS:
		WndMain_EditLayouts();
		break;
	case ID_WINDOW_STYLEEDITOR:
		WndMain_ToggleStyleEditor();
		break;
	case ID_WINDOW_UNLOCK2D:
		g_bUnlock2D = !g_bUnlock2D;
		break;

	//===================================
	// help menu
	//===================================
	case ID_HELP_HELP:
		// sikk - TODO: Compile a manual for QE3 and change link
		ShellExecute(NULL, "open", "docs\\QuakeEd3.chm", NULL, NULL, 1);
		break;

	case ID_HELP_KEYLIST:
		DoKeylist();
		break;
	case ID_HELP_MOUSELIST:
		DoMouselist();
		break;
	case ID_HELP_ERICWDOCS:
		ShellExecute(NULL, "open", "https://ericw-tools.readthedocs.io/en/latest/index.html", NULL, NULL, SW_SHOWNORMAL);
		break;
	case ID_HELP_GITHUB:
		ShellExecute(NULL, "open", "https://github.com/evillair-dev/SlipgateEd", NULL, NULL, SW_SHOWNORMAL);
		break;

	case ID_HELP_ABOUT:
		DoAbout();
		break;
	case ID_HELP_UPDATE:
		UpdateCheck::Run(true);
		break;
	case ID_HELP_UPDATE_STARTUP:
		g_cfgUI.UpdateCheck ^= true;
		break;

	default:
		return FALSE;
	}

	// sikk - Update Menu & Toolbar so state chages take effect
	WndMain_UpdateMenu();

	return TRUE;
}

/*
==================
WndMain_UpdateMenu
==================
*/
#pragma warning(disable : 4800)     // shutup int to bool conversion warning
void WndMain_UpdateMenuFilters(HMENU hMenu)
{
	EntFilter::FillMenu(hMenu);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWAXIS, g_cfgUI.ShowAxis);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWBLOCKS, g_cfgUI.ShowBlocks);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWCAMERAGRID, g_cfgUI.ShowCameraGrid);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWCOORDINATES, g_cfgUI.ShowCoordinates);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWLIGHTRADIUS, g_cfgUI.ShowLightRadius);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWMAPBOUNDARY, g_cfgUI.ShowMapBoundary);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWNAMES, g_cfgUI.ShowNames);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWSIZEINFO, g_cfgUI.ShowSizeInfo);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWWORKZONE, g_cfgUI.ShowWorkzone);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWANGLES, g_cfgUI.ShowAngles);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWGROUPNAMES, g_cfgUI.ShowGroupNames);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWGROUPWIRE, g_cfgUI.ShowGroupWire);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWNOTES, g_cfgUI.ShowNotes);
	WndMain_CheckMenuItem(hMenu, ID_REGION_COMPILE, g_map.regionCompile);
	EnableMenuItem(hMenu, ID_SELECTION_CSGINTERSECT, Selection::NumBrushes() > 1 ? MF_ENABLED : MF_GRAYED);
	WndMain_CheckMenuItem(hMenu, ID_HELP_UPDATE_STARTUP, g_cfgUI.UpdateCheck);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWMONSTERHULLS, g_cfgUI.ShowMonsterHulls);
	EnableMenuItem(hMenu, ID_ARRAY_BRIDGE, Bridge::CanOpen() ? MF_ENABLED : MF_GRAYED);
	EnableMenuItem(hMenu, ID_GENERATE_BRIDGE, Bridge::CanOpen() ? MF_ENABLED : MF_GRAYED);
	EnableMenuItem(hMenu, ID_ARRAY_SCATTER, Scatter::CanOpen() ? MF_ENABLED : MF_GRAYED);
	EnableMenuItem(hMenu, ID_SELECTION_ARRAY, (Selection::g_selMode == sel_brush && Selection::HasBrushes()) ? MF_ENABLED : MF_GRAYED);
	EnableMenuItem(hMenu, ID_GENERATE_WEAPONPAD, Modify::CanInsertWeaponSpawnpad() ? MF_ENABLED : MF_GRAYED);
	Modify::UpdateConvertMenu(hMenu);
	EnableMenuItem(hMenu, ID_GENERATE_TERRAIN, (Terrain::CanOpen() || Terrain::active) ? MF_ENABLED : MF_GRAYED);
	EnableMenuItem(hMenu, ID_GENERATE_PIPE, (Curves::CanOpen() && !Curves::active) ? MF_ENABLED : MF_GRAYED);
	EnableMenuItem(hMenu, ID_SELECTION_GROUP, Groups::CanGroup() ? MF_ENABLED : MF_GRAYED);
	EnableMenuItem(hMenu, ID_SELECTION_UNGROUP, Groups::CanUngroup() ? MF_ENABLED : MF_GRAYED);
	EnableMenuItem(hMenu, ID_SELECTION_MERGEGROUPS, Groups::CanMerge() ? MF_ENABLED : MF_GRAYED);
	EnableMenuItem(hMenu, ID_SELECTION_RENAMEGROUPS, Groups::CanRename() ? MF_ENABLED : MF_GRAYED);

	WndMain_CheckMenuItem(hMenu, ID_TEXTURES_HIDEUNUSED, g_cfgUI.HideUnusedTextures);

	WndMain_CheckMenuItem(hMenu, ID_TARGETLINES_ALL, g_cfgUI.PathlineMode == TargetGraph::tgm_all);
	WndMain_CheckMenuItem(hMenu, ID_TARGETLINES_SEL, g_cfgUI.PathlineMode == TargetGraph::tgm_selected);
	WndMain_CheckMenuItem(hMenu, ID_TARGETLINES_SELPATH, g_cfgUI.PathlineMode == TargetGraph::tgm_selected_path);
	WndMain_CheckMenuItem(hMenu, ID_TARGETLINES_NONE, g_cfgUI.PathlineMode == TargetGraph::tgm_none);

	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWCLIP, !(g_cfgUI.ViewFilter & BFL_CLIP));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWBRUSHENTS, !(g_cfgUI.ViewFilter & EFL_BRUSHENTITY));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWPOINTENTS, !(g_cfgUI.ViewFilter & EFL_POINTENTITY));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWFUNCWALL, !(g_cfgUI.ViewFilter & EFL_FUNCWALL));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWLIGHTS, !(g_cfgUI.ViewFilter & EFL_LIGHT));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWSKY, !(g_cfgUI.ViewFilter & BFL_SKY));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWWATER, !(g_cfgUI.ViewFilter & BFL_LIQUID));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWWORLD, !(g_cfgUI.ViewFilter & EFL_WORLDSPAWN));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWSKIP, !(g_cfgUI.ViewFilter & BFL_SKIP));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWHINT, !(g_cfgUI.ViewFilter & BFL_HINT));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWDETAIL, !(g_cfgUI.ViewFilter & EFL_DETAIL));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWMONSTERS, !(g_cfgUI.ViewFilter & EFL_MONSTER));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWPLAYERSTARTS, !(g_cfgUI.ViewFilter & EFL_PLAYERSTART));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWTRIGGERS, !(g_cfgUI.ViewFilter & EFL_TRIGGER));
	WndMain_UpdateToggleBand();

	CheckMenuItem(hMenu, ID_FILTER_SHOWEASYSKILL, MF_UNCHECKED);
	CheckMenuItem(hMenu, ID_FILTER_SHOWMEDIUMSKILL, MF_UNCHECKED);
	CheckMenuItem(hMenu, ID_FILTER_SHOWHARDSKILL, MF_UNCHECKED);
	CheckMenuItem(hMenu, ID_FILTER_SHOWDEATHMATCH, MF_UNCHECKED);
	CheckMenuItem(hMenu, ID_FILTER_SHOWALLSKILLS, MF_UNCHECKED);
	if (g_cfgUI.ViewFilter & EFL_EASY)
		CheckMenuItem(hMenu, ID_FILTER_SHOWEASYSKILL, MF_CHECKED);
	else if (g_cfgUI.ViewFilter & EFL_MEDIUM)
		CheckMenuItem(hMenu, ID_FILTER_SHOWMEDIUMSKILL, MF_CHECKED);
	else if (g_cfgUI.ViewFilter & EFL_HARD)
		CheckMenuItem(hMenu, ID_FILTER_SHOWHARDSKILL, MF_CHECKED);
	else if (g_cfgUI.ViewFilter & EFL_DEATHMATCH)
		CheckMenuItem(hMenu, ID_FILTER_SHOWDEATHMATCH, MF_CHECKED);
	else
		CheckMenuItem(hMenu, ID_FILTER_SHOWALLSKILLS, MF_CHECKED);
}

/*
==================
WndMain_UpdateMenu
==================
*/
void WndMain_UpdateMenu ()
{
	HMENU hMenu = GetMenu(g_hwndMain);

//===================================
// Edit Menu
//===================================
	// lunaran - leave cut/copy/paste always enabled, so they work in the console and other text fields

	// Undo
	EnableMenuItem(hMenu, ID_EDIT_UNDO, g_cmdQueue.CanUndo() ? MF_ENABLED : MF_GRAYED);
	SendMessage(g_hwndToolbar[1], TB_SETSTATE, (WPARAM)ID_EDIT_UNDO, g_cmdQueue.CanUndo() ? (LPARAM)TBSTATE_ENABLED : (LPARAM)0);
	// Redo
	EnableMenuItem(hMenu, ID_EDIT_REDO, g_cmdQueue.CanRedo() ? MF_ENABLED : MF_GRAYED);
	SendMessage(g_hwndToolbar[1], TB_SETSTATE, (WPARAM)ID_EDIT_REDO, g_cmdQueue.CanRedo() ? (LPARAM)TBSTATE_ENABLED : (LPARAM)0);

//===================================
// View Menu
//===================================
	// Toolbar Bands
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_FILEBAND,		IsWindowVisible(g_hwndToolbar[0]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_EDITBAND,		IsWindowVisible(g_hwndToolbar[1]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_WINDOWBAND,	IsWindowVisible(g_hwndToolbar[2]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_EDIT2BAND,		IsWindowVisible(g_hwndToolbar[3]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_SELECTBAND,	IsWindowVisible(g_hwndToolbar[4]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_CSGBAND,		IsWindowVisible(g_hwndToolbar[5]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_MODEBAND,		IsWindowVisible(g_hwndToolbar[6]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_ENTITYBAND,	IsWindowVisible(g_hwndToolbar[7]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_BRUSHBAND,		IsWindowVisible(g_hwndToolbar[8]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_TEXTUREBAND,	IsWindowVisible(g_hwndToolbar[9]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_VIEWBAND,		IsWindowVisible(g_hwndToolbar[10]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_MISCBAND,		IsWindowVisible(g_hwndToolbar[11]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_TOGGLEBAND,	IsWindowVisible(g_hwndToolbar[12]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_LIGHTBAND,	IsWindowVisible(g_hwndToolbar[13]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOOLBAR_SELSETSBAND,	IsWindowVisible(g_hwndToolbar[14]));

	// Status Bar
	WndMain_CheckMenuItem(hMenu, ID_VIEW_STATUSBAR,	IsWindowVisible(g_hwndStatus));
	// XY Windows
	WndMain_CheckMenuItem(hMenu, ID_WINDOW_VIEWPORTA,	WndMain_Layout() == LAYOUT_A && !WndMain_CustomLayoutOn() && !WndMain_FloatViewsOn());
	WndMain_CheckMenuItem(hMenu, ID_WINDOW_VIEWPORTB,	WndMain_Layout() == LAYOUT_B && !WndMain_CustomLayoutOn() && !WndMain_FloatViewsOn());
	WndMain_CheckMenuItem(hMenu, ID_WINDOW_VIEWPORTC,	WndMain_Layout() == LAYOUT_C);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_CAMERA,	IsWindowVisible(g_hwndCamera));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_CONSOLE,	WndMain_ConsoleShown());
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWBOXES,	g_bBoxEntities);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_ANIMTEX,	Textures::animate);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_ANIMMODELS,	g_bAnimModels);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_GAMEVIEW,	g_bGameView);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_FOG,	g_cfgUI.FogOn != 0);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWLIGHTMARKERS,	g_bShowLights);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWLIGHTMODELS,	g_bShowLightModels);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_LIGHTPREVIEW,	g_cfgUI.EnhancedLighting != 0);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_QUICKLIGHT,	QuickLight::enabled && QuickLight::Loaded());
	WndMain_CheckMenuItem(hMenu, ID_VIEW_SHOWFACEGRID,	g_bShowFaceGrid);
	WndMain_CheckMenuItem(hMenu, ID_GRID_FACES,			g_bShowFaceGrid);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_HIDEOCCLUDED, g_cfgUI.HideOccluded);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_FENCEALPHA,	g_bFenceAlpha);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TEXIMAGES,		TexImages::enabled);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_GRAYSELTEX,	g_bGraySelTex);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_GRAYLIGHT,	g_bGrayLight);
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOGGLE_XY,	IsWindowVisible(g_hwndGrid[0]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOGGLE_XZ,	IsWindowVisible(g_hwndGrid[2]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOGGLE_YZ,	IsWindowVisible(g_hwndGrid[1]));
	WndMain_CheckMenuItem(hMenu, ID_VIEW_TOGGLE_Z,	WndMain_ZShown());
	WndMain_CheckMenuItem(hMenu, ID_WINDOW_SPLITPANES,	WndMain_CustomLayoutOn());
	WndMain_CheckMenuItem(hMenu, ID_WINDOW_UNLOCK2D, !g_bUnlock2D);	// "Link 2D Views": on = synced
	WndMain_UpdatePanelButtons();
	EnableMenuItem(hMenu, ID_WINDOW_SAVELAYOUT, WndMain_CanSaveLayout() ? MF_ENABLED : MF_GRAYED);
	WndMain_FillPresetMenu(hMenu);

	// Cubic Clipping
	WndMain_CheckMenuItem(hMenu, ID_VIEW_CUBICCLIP, g_cfgEditor.CubicClip);
	SendMessage(g_hwndToolbar[10], TB_CHECKBUTTON, (WPARAM)ID_VIEW_CUBICCLIP, (g_cfgEditor.CubicClip ? (LPARAM)TRUE : (LPARAM)FALSE));
	// Filter Commands

	WndMain_UpdateMenuFilters(hMenu);

//===================================
// Selection Menu
//===================================
	{
		bool modeCheck;

		// Clipper Mode
		modeCheck = (dynamic_cast<ClipTool*>(Tool::ModalTool()) != nullptr);
		WndMain_CheckMenuItem(hMenu, ID_SELECTION_CLIPPER, modeCheck);
		SendMessage(g_hwndToolbar[6], TB_CHECKBUTTON, (WPARAM)ID_SELECTION_CLIPPER, (modeCheck ? (LPARAM)TRUE : (LPARAM)FALSE));

		// Drag Edge Mode 
		GeoTool* gt;
		gt = dynamic_cast<GeoTool*>(Tool::ModalTool());
		modeCheck = (gt && (gt->mode & GeoTool::GT_EDGE));
		WndMain_CheckMenuItem(hMenu, ID_SELECTION_DRAGEDGES, modeCheck);
		SendMessage(g_hwndToolbar[6], TB_CHECKBUTTON, (WPARAM)ID_SELECTION_DRAGEDGES, (modeCheck ? (LPARAM)TRUE : (LPARAM)FALSE));

		// Drag Vertex Mode 
		modeCheck = (gt && (gt->mode & GeoTool::GT_VERTEX));
		WndMain_CheckMenuItem(hMenu, ID_SELECTION_DRAGVERTICES, modeCheck);
		SendMessage(g_hwndToolbar[6], TB_CHECKBUTTON, (WPARAM)ID_SELECTION_DRAGVERTICES, (modeCheck ? (LPARAM)TRUE : (LPARAM)FALSE));

		// Drag Face Mode 
		modeCheck = (gt && (gt->mode & GeoTool::GT_FACE));
		WndMain_CheckMenuItem(hMenu, ID_SELECTION_DRAGFACES, modeCheck);
		SendMessage(g_hwndToolbar[6], TB_CHECKBUTTON, (WPARAM)ID_SELECTION_DRAGFACES, (modeCheck ? (LPARAM)TRUE : (LPARAM)FALSE));

		modeCheck = (dynamic_cast<PolyTool*>(Tool::ModalTool()) != nullptr);
		WndMain_CheckMenuItem(hMenu, ID_TOOLS_DRAWBRUSHESTOOL, modeCheck);
		SendMessage(g_hwndToolbar[6], TB_CHECKBUTTON, (WPARAM)ID_TOOLS_DRAWBRUSHESTOOL, (modeCheck ? (LPARAM)TRUE : (LPARAM)FALSE));
	}

//===================================
// Grid Menu
//===================================
	WndMain_CheckMenuItem(hMenu, ID_GRID_TOGGLE, g_qeglobals.d_bShowGrid);
	WndMain_CheckMenuItem(hMenu, ID_GRID_SNAPTOGRID, g_qeglobals.bGridSnap);

//===================================
// Texture Menu
//===================================
	WndMain_CheckMenuItem(hMenu, ID_TEXTURES_LOCK, g_qeglobals.d_bTextureLock);
	WndMain_CheckMenuItem(hMenu, ID_TEXTURES_VERTEXLOCK, g_cfgUI.TextureVertexLock);

//===================================
// Region Menu
//===================================
	EnableMenuItem(hMenu, ID_REGION_SETXZ, (g_wndGrid[2]->IsOpen() ? MF_ENABLED : MF_GRAYED));
	EnableMenuItem(hMenu, ID_REGION_SETYZ, (g_wndGrid[1]->IsOpen() ? MF_ENABLED : MF_GRAYED));

	Ext::UpdateMenus(hMenu);
}

/*
============
WndMain_ViewFilterPopup
============
*/
void WndMain_ViewFilterPopup()
{
	BOOL	retval;
	POINT	point;

	HMENU	menu = GetSubMenu(LoadMenu(g_qeglobals.d_hInstance, MAKEINTRESOURCE(IDR_POPUP_FILTER)), 0);

	WndMain_UpdateMenuFilters(menu);

	GetCursorPos(&point);

	retval = TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_NONOTIFY | TPM_RETURNCMD | TPM_RIGHTBUTTON, point.x, point.y, 0, g_hwndRebar, NULL);

	PostMessage(g_hwndMain, WM_COMMAND, retval, 0);

	DestroyMenu(menu);
}

/*
==================
WndMain_CheckMenuItem
==================
*/
void WndMain_CheckMenuItem(HMENU hMenu, unsigned item, bool check)
{
	CheckMenuItem(hMenu, item, (check ? MF_CHECKED : MF_UNCHECKED));
}

/*
==================
WndMain_ToggleViewFilter
==================
*/
void WndMain_ToggleViewFilter(int filt)
{
	g_cfgUI.ViewFilter ^= filt;
	WndMain_UpdateToggleBand();
	WndMain_UpdateWindows(W_SCENE | W_TARGETGRAPH);
}

/*
==================
WndMain_UpdateToggleBand

the Toggle Band's hide buttons stay pressed while what they hide is filtered out;
the Skip button stays pressed while skip faces are shown
==================
*/
void WndMain_UpdateToggleBand()
{
	HWND tb = g_hwndToolbar[12];
	if (!tb)
		return;
	SendMessage(tb, TB_CHECKBUTTON, (WPARAM)ID_TOGGLE_HIDETRIGGERS, (g_cfgUI.ViewFilter & EFL_TRIGGER) ? FALSE : TRUE);
	SendMessage(tb, TB_CHECKBUTTON, (WPARAM)ID_TOGGLE_HIDECLIP, (g_cfgUI.ViewFilter & BFL_CLIP) ? FALSE : TRUE);
	SendMessage(tb, TB_CHECKBUTTON, (WPARAM)ID_TOGGLE_HIDEHINT, (g_cfgUI.ViewFilter & BFL_HINT) ? FALSE : TRUE);
	SendMessage(tb, TB_CHECKBUTTON, (WPARAM)ID_TOGGLE_HIDEDETAIL, (g_cfgUI.ViewFilter & EFL_DETAIL) ? TRUE : FALSE);
	SendMessage(tb, TB_CHECKBUTTON, (WPARAM)ID_TOGGLE_SHOWSKIP, (g_cfgUI.ViewFilter & BFL_SKIP) ? FALSE : TRUE);
	SendMessage(tb, TB_CHECKBUTTON, (WPARAM)ID_VIEW_GAMEVIEW, g_bGameView ? TRUE : FALSE);
	if (HWND lb = g_hwndToolbar[13])
	{
		SendMessage(lb, TB_CHECKBUTTON, (WPARAM)ID_VIEW_LIGHTPREVIEW, g_cfgUI.EnhancedLighting ? TRUE : FALSE);
		SendMessage(lb, TB_CHECKBUTTON, (WPARAM)ID_VIEW_QUICKLIGHT, (QuickLight::enabled && QuickLight::Loaded()) ? TRUE : FALSE);
	}
}

/*
==================
WndMain_RotForModifiers
==================
*/
int WndMain_RotForModifiers()
{
	if (Keys::Angle()) return Keys::Angle();	// its own shortcut: Alt+R / Ctrl+Alt+R, or one from Preferences
	if (GetKeyState(VK_MENU) < 0) return (GetKeyState(VK_CONTROL) < 0) ? -45 : 45;
	if (GetKeyState(VK_SHIFT) < 0) return 180;
	if (GetKeyState(VK_CONTROL) < 0) return -90;
	return 90;
}


/*
==============
WndMain_UpdateMRU

open recent file wId (from 1); drops it from the list if it is gone
==============
*/
BOOL WndMain_UpdateMRU(WORD wId)
{
	// lunaran: save confirmation from MRU
	if (!ConfirmModified())
		return FALSE;

	std::string fileName;
	if (!Mru::Get(wId, fileName))
		return FALSE;

	DWORD attr = GetFileAttributesA(fileName.c_str());
	BOOL fExist = attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
	if (fExist)
	{
		Mru::Add(fileName);	// to the top
		g_map.Load(fileName);
	}
	else
	{
		Log::Warning(_S("%s not found on disk!") << fileName);
		Mru::Remove(wId);
	}

	// Refresh the File menu.
	Mru::PlaceInMenu(GetSubMenu(GetMenu(g_hwndMain), 0), ID_FILE_EXIT);

	return fExist;
}

/*
==============
WndMain_AddMRUItem
==============
*/
void WndMain_AddMRUItem(LPSTR lpItem)
{
	Mru::Add(lpItem ? lpItem : "");
	Mru::PlaceInMenu(GetSubMenu(GetMenu(g_hwndMain), 0), ID_FILE_EXIT);
}

/*
==============
WndMain_CreateMRU
==============
*/
void WndMain_CreateMRU()
{
	Mru::Load(QE3_WIN_REGISTRY_MRU);
	Mru::PlaceInMenu(GetSubMenu(GetMenu(g_hwndMain), 0), ID_FILE_EXIT);
}

/*
==============
WndMain_DestroyMRU
==============
*/
void WndMain_DestroyMRU()
{
	Mru::Save(QE3_WIN_REGISTRY_MRU);
}

// 3D view menu "Start from Here": build and run with the player start moved for that build only
void WndMain_StartFromHere(vec3 org, float yaw)
{
	Build::StartFromHere(org, yaw);
}
